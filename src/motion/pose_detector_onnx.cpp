#include <onnxruntime_cxx_api.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <thread>
#include <vector>

#include "motion/executable_folder.h"
#include "motion/pose_detector.h"

// RTMPose (OpenMMLab, Apache-2.0), body7 training, Halpe 26 joints, run by ONNX Runtime (MIT) on
// the CPU. The model looks at a 192 x 256 crop around the person and answers, for each joint,
// how likely each column and each row is (SimCC); the most likely column and row are the joint.

namespace
{
constexpr int inputWidth = 192;
constexpr int inputHeight = 256;
constexpr double inputAspect = static_cast<double>(inputWidth) / inputHeight;
constexpr double cropPadding = 1.25;   // the margin RTMPose was trained with
constexpr double followMargin = 0.15;  // extra room around the last pose, for the move to the next frame
constexpr double locationsPerPixel = 2.0;
constexpr double lostQuality = 0.3;  // average confidence of the main joints below which the person is lost
constexpr int mainJointCount = 17;   // the COCO joints, from the nose to the ankles
constexpr std::array<float, 3> channelMeans{123.675f, 116.28f, 103.53f};
constexpr std::array<float, 3> channelDeviations{58.395f, 57.12f, 57.375f};
constexpr int halpeJointCount = 26;
static_assert(halpeJointCount == jointCount, "Joint follows the Halpe 26 order");

struct Box
{
   double left = 0;
   double top = 0;
   double right = 0;
   double bottom = 0;
};

Ort::Env& runtime()
{
   static Ort::Env env(ORT_LOGGING_LEVEL_ERROR, "pose");
   return env;
}

std::filesystem::path modelFile()
{
   return executableFolder() / "models" / POSE_MODEL_FILE_NAME;
}

double quality(const BodyFrame& body)
{
   double sum = 0;
   for (int i = 0; i < mainJointCount; ++i)
   {
      sum += body.joints[i].confidence;
   }
   return sum / mainJointCount;
}

// The box around the seen joints, with room for the next frame's move.
std::optional<Box> boxAround(const BodyFrame& body)
{
   Box box{1e9, 1e9, -1e9, -1e9};
   int seen = 0;
   for (const JointSample& joint : body.joints)
   {
      if (!isSeen(joint))
      {
         continue;
      }
      box.left = std::min(box.left, joint.position.x);
      box.top = std::min(box.top, joint.position.y);
      box.right = std::max(box.right, joint.position.x);
      box.bottom = std::max(box.bottom, joint.position.y);
      ++seen;
   }
   if (seen < 2)
   {
      return std::nullopt;
   }
   const double marginX = (box.right - box.left) * followMargin;
   const double marginY = (box.bottom - box.top) * followMargin;
   return Box{box.left - marginX, box.top - marginY, box.right + marginX, box.bottom + marginY};
}

// Where to look for a person who is not followed yet: the whole picture, and three overlapping
// squares along its longer side for a person who fills only part of it.
std::vector<Box> searchBoxes(const Image& image)
{
   const double w = image.width;
   const double h = image.height;
   std::vector<Box> boxes{{0, 0, w, h}};
   const double side = std::min(w, h);
   for (const double share : {0.0, 0.5, 1.0})
   {
      if (w > h)
      {
         const double left = (w - side) * share;
         boxes.push_back({left, 0, left + side, h});
      }
      else if (h > w)
      {
         const double top = (h - side) * share;
         boxes.push_back({0, top, w, top + side});
      }
   }
   return boxes;
}

float sampleChannel(const Image& image, double x, double y, int channel)
{
   const int x0 = static_cast<int>(std::floor(x));
   const int y0 = static_cast<int>(std::floor(y));
   const double fx = x - x0;
   const double fy = y - y0;
   auto at = [&](int px, int py) -> double
   {
      if ((px < 0) || (py < 0) || (px >= image.width) || (py >= image.height))
      {
         return 0.0;
      }
      const Rgba& p = image.at(px, py);
      return (channel == 0) ? p.r : ((channel == 1) ? p.g : p.b);
   };
   const double top = at(x0, y0) * (1 - fx) + at(x0 + 1, y0) * fx;
   const double bottom = at(x0, y0 + 1) * (1 - fx) + at(x0 + 1, y0 + 1) * fx;
   return static_cast<float>(top * (1 - fy) + bottom * fy);
}

int argmax(const float* values, int count, float& best)
{
   const float* top = std::max_element(values, values + count);
   best = *top;
   return static_cast<int>(top - values);
}

class RtmPoseDetector : public PoseDetector
{
public:
   explicit RtmPoseDetector(Ort::Session session) : _session(std::move(session))
   {
   }

   BodyFrame detect(const Image& frame) override
   {
      if (_followed)
      {
         const BodyFrame body = estimate(frame, *_followed);
         if (quality(body) >= lostQuality)
         {
            _followed = boxAround(body);
            return body;
         }
      }
      const BodyFrame body = search(frame);
      _followed = (quality(body) >= lostQuality) ? boxAround(body) : std::nullopt;
      return body;
   }

private:
   BodyFrame search(const Image& frame)
   {
      BodyFrame best;
      for (const Box& box : searchBoxes(frame))
      {
         const BodyFrame body = estimate(frame, box);
         if (quality(body) > quality(best))
         {
            best = body;
         }
      }
      // A second look, framed around the person, is sharper than the first over the whole picture.
      if (const auto box = boxAround(best))
      {
         const BodyFrame refined = estimate(frame, *box);
         if (quality(refined) >= quality(best))
         {
            return refined;
         }
      }
      return best;
   }

   BodyFrame estimate(const Image& frame, const Box& box)
   {
      const double centreX = (box.left + box.right) * 0.5;
      const double centreY = (box.top + box.bottom) * 0.5;
      double width = (box.right - box.left) * cropPadding;
      double height = (box.bottom - box.top) * cropPadding;
      if (width > height * inputAspect)
      {
         height = width / inputAspect;
      }
      else
      {
         width = height * inputAspect;
      }
      const double pixel = width / inputWidth;
      fillInput(frame, centreX - width * 0.5, centreY - height * 0.5, pixel);
      return run(centreX - width * 0.5, centreY - height * 0.5, pixel);
   }

   // The crop as the model wants it: colour planes, each pixel centred and scaled.
   void fillInput(const Image& frame, double left, double top, double pixel)
   {
      _input.resize(static_cast<size_t>(3 * inputWidth * inputHeight));
      for (int channel = 0; channel < 3; ++channel)
      {
         float* plane = _input.data() + static_cast<size_t>(channel) * inputWidth * inputHeight;
         for (int v = 0; v < inputHeight; ++v)
         {
            for (int u = 0; u < inputWidth; ++u)
            {
               const float value = sampleChannel(frame, left + u * pixel, top + v * pixel, channel);
               plane[v * inputWidth + u] = (value - channelMeans[channel]) / channelDeviations[channel];
            }
         }
      }
   }

   BodyFrame run(double left, double top, double pixel)
   {
      const std::array<int64_t, 4> shape{1, 3, inputHeight, inputWidth};
      const Ort::MemoryInfo memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
      Ort::Value input = Ort::Value::CreateTensor<float>(memory, _input.data(), _input.size(), shape.data(), shape.size());
      const char* inputNames[] = {"input"};
      const char* outputNames[] = {"simcc_x", "simcc_y"};
      std::vector<Ort::Value> outputs = _session.Run(Ort::RunOptions{nullptr}, inputNames, &input, 1, outputNames, 2);
      const std::vector<int64_t> xShape = outputs[0].GetTensorTypeAndShapeInfo().GetShape();
      const std::vector<int64_t> yShape = outputs[1].GetTensorTypeAndShapeInfo().GetShape();
      const int joints = static_cast<int>(std::min<int64_t>(xShape[1], jointCount));
      const int columns = static_cast<int>(xShape[2]);
      const int rows = static_cast<int>(yShape[2]);
      const float* xs = outputs[0].GetTensorData<float>();
      const float* ys = outputs[1].GetTensorData<float>();
      BodyFrame body;
      for (int j = 0; j < joints; ++j)
      {
         float bestX = 0;
         float bestY = 0;
         const int column = argmax(xs + static_cast<size_t>(j) * columns, columns, bestX);
         const int row = argmax(ys + static_cast<size_t>(j) * rows, rows, bestY);
         body.joints[j].position = {left + column / locationsPerPixel * pixel, top + row / locationsPerPixel * pixel};
         body.joints[j].confidence = std::max(0.0, (bestX + bestY) * 0.5);
      }
      return body;
   }

   Ort::Session _session;
   std::vector<float> _input;
   std::optional<Box> _followed;
};
}  // namespace

std::optional<std::string> missingPoseTracking()
{
   const std::filesystem::path model = modelFile();
   if (!std::filesystem::is_regular_file(model))
   {
      return "The pose model is missing: " + model.string() + ". It comes with Kinetik: unpack Kinetik again to get it back.";
   }
   return std::nullopt;
}

std::expected<std::unique_ptr<PoseDetector>, std::string> createPoseDetector()
{
   if (const auto missing = missingPoseTracking())
   {
      return std::unexpected(*missing);
   }
   const std::filesystem::path model = modelFile();
   try
   {
      Ort::SessionOptions options;
      options.SetIntraOpNumThreads(static_cast<int>(std::max(1u, std::thread::hardware_concurrency() / 2)));
      options.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
      Ort::Session session(runtime(), model.c_str(), options);
      return std::make_unique<RtmPoseDetector>(std::move(session));
   }
   catch (const Ort::Exception& error)
   {
      return std::unexpected(std::string("The pose model could not be loaded: ") + error.what());
   }
}
