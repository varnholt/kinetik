#include <onnxruntime_cxx_api.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <span>
#include <thread>
#include <vector>

#include "io/executable_folder.h"
#include "motion/hand_crop.h"
#include "motion/pose_detector.h"

// RTMPose (OpenMMLab, Apache-2.0), run by ONNX Runtime (MIT) on the CPU: the body model (body7
// training, Halpe 26 joints) looks at a 192 x 256 crop around the person, the hand model (hand5
// training, 21 joints) at a 256 x 256 crop around each hand. Both answer, for each joint, how
// likely each column and each row is (SimCC); the most likely column and row are the joint.

namespace
{
constexpr int bodyInputWidth = 192;
constexpr int bodyInputHeight = 256;
constexpr int handInputSide = 256;
constexpr double cropPadding = 1.25;   // the margin RTMPose was trained with
constexpr double followMargin = 0.15;  // extra room around the last pose, for the move to the next frame
constexpr double locationsPerPixel = 2.0;
constexpr double lostQuality = 0.3;  // average confidence of the main joints below which the person is lost
constexpr std::array<float, 3> channelMeans{123.675f, 116.28f, 103.53f};
constexpr std::array<float, 3> channelDeviations{58.395f, 57.12f, 57.375f};
constexpr int halpeJointCount = 26;
static_assert(halpeJointCount == bodyJointCount, "Joint follows the Halpe 26 order");
// The hand model's joints: the wrist, then each finger from the palm to the tip, as Joint has them.
constexpr int handJointCount = 21;
// The hand model's wrist must lie this close to the body model's, in crop sides: on a picture
// without a hand the model is about as confident, but puts the wrist anywhere.
constexpr double wristAgreement = 0.35;
static_assert(handJointCount == 1 + fingerJointsPerHand, "the fingers follow the hand model's order");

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

std::filesystem::path handModelFile()
{
   return executableFolder() / "models" / HAND_MODEL_FILE_NAME;
}

Ort::Session loadSession(const std::filesystem::path& model)
{
   Ort::SessionOptions options;
   options.SetIntraOpNumThreads(static_cast<int>(std::max(1u, std::thread::hardware_concurrency() / 2)));
   options.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
   return Ort::Session(runtime(), model.c_str(), options);
}

double averageConfidence(std::span<const JointSample> joints)
{
   double sum = 0;
   for (const JointSample& joint : joints)
   {
      sum += joint.confidence;
   }
   return joints.empty() ? 0.0 : sum / static_cast<double>(joints.size());
}

double quality(const BodyFrame& body)
{
   return averageConfidence(std::span(body.joints).first(mainJointCount));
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

// One RTMPose model: it finds its joints in a crop of the picture of its own size.
class SimccModel
{
public:
   SimccModel(Ort::Session session, int inputWidth, int inputHeight)
       : _session(std::move(session)), _inputWidth(inputWidth), _inputHeight(inputHeight)
   {
   }

   std::vector<JointSample> estimate(const Image& frame, const Box& box)
   {
      const double centreX = (box.left + box.right) * 0.5;
      const double centreY = (box.top + box.bottom) * 0.5;
      const double aspect = static_cast<double>(_inputWidth) / _inputHeight;
      double width = (box.right - box.left) * cropPadding;
      double height = (box.bottom - box.top) * cropPadding;
      if (width > height * aspect)
      {
         height = width / aspect;
      }
      else
      {
         width = height * aspect;
      }
      const double pixel = width / _inputWidth;
      fillInput(frame, centreX - width * 0.5, centreY - height * 0.5, pixel);
      return run(centreX - width * 0.5, centreY - height * 0.5, pixel);
   }

private:
   // The crop as the model wants it: colour planes, each pixel centred and scaled.
   void fillInput(const Image& frame, double left, double top, double pixel)
   {
      const size_t planeSize = static_cast<size_t>(_inputWidth) * _inputHeight;
      _input.resize(3 * planeSize);
      for (int channel = 0; channel < 3; ++channel)
      {
         float* plane = _input.data() + static_cast<size_t>(channel) * planeSize;
         for (int v = 0; v < _inputHeight; ++v)
         {
            for (int u = 0; u < _inputWidth; ++u)
            {
               const float value = sampleChannel(frame, left + u * pixel, top + v * pixel, channel);
               plane[v * _inputWidth + u] = (value - channelMeans[channel]) / channelDeviations[channel];
            }
         }
      }
   }

   std::vector<JointSample> run(double left, double top, double pixel)
   {
      const std::array<int64_t, 4> shape{1, 3, _inputHeight, _inputWidth};
      const Ort::MemoryInfo memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
      Ort::Value input = Ort::Value::CreateTensor<float>(memory, _input.data(), _input.size(), shape.data(), shape.size());
      const char* inputNames[] = {"input"};
      const char* outputNames[] = {"simcc_x", "simcc_y"};
      std::vector<Ort::Value> outputs = _session.Run(Ort::RunOptions{nullptr}, inputNames, &input, 1, outputNames, 2);
      const std::vector<int64_t> xShape = outputs[0].GetTensorTypeAndShapeInfo().GetShape();
      const std::vector<int64_t> yShape = outputs[1].GetTensorTypeAndShapeInfo().GetShape();
      const int joints = static_cast<int>(xShape[1]);
      const int columns = static_cast<int>(xShape[2]);
      const int rows = static_cast<int>(yShape[2]);
      const float* xs = outputs[0].GetTensorData<float>();
      const float* ys = outputs[1].GetTensorData<float>();
      std::vector<JointSample> found(static_cast<size_t>(joints));
      for (int j = 0; j < joints; ++j)
      {
         float bestX = 0;
         float bestY = 0;
         const int column = argmax(xs + static_cast<size_t>(j) * columns, columns, bestX);
         const int row = argmax(ys + static_cast<size_t>(j) * rows, rows, bestY);
         found[j].position = {left + column / locationsPerPixel * pixel, top + row / locationsPerPixel * pixel};
         found[j].confidence = std::max(0.0, (bestX + bestY) * 0.5);
      }
      return found;
   }

   Ort::Session _session;
   int _inputWidth = 0;
   int _inputHeight = 0;
   std::vector<float> _input;
};

class RtmPoseDetector : public PoseDetector
{
public:
   RtmPoseDetector(SimccModel body, std::optional<SimccModel> hands) : _body(std::move(body)), _hands(std::move(hands))
   {
   }

   BodyFrame detect(const Image& frame) override
   {
      BodyFrame body = detectBody(frame);
      if (_hands)
      {
         addFingers(frame, body, Hand::Left);
         addFingers(frame, body, Hand::Right);
      }
      return body;
   }

private:
   BodyFrame detectBody(const Image& frame)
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
      const std::vector<JointSample> found = _body.estimate(frame, box);
      BodyFrame body;
      std::copy_n(found.begin(), std::min<size_t>(found.size(), bodyJointCount), body.joints.begin());
      return body;
   }

   // The fingers of one hand, looked for beyond its wrist. A hand the model is unsure of as a
   // whole, or whose wrist it finds elsewhere than the body model did, is left out, so a blurred or
   // hidden hand does not turn into fingers pointing anywhere.
   void addFingers(const Image& frame, BodyFrame& body, Hand hand)
   {
      const auto crop = handCrop(body, hand);
      if (!crop)
      {
         return;
      }
      const double half = crop->side * 0.5;
      const Box box{crop->centre.x - half, crop->centre.y - half, crop->centre.x + half, crop->centre.y + half};
      const std::vector<JointSample> found = _hands->estimate(frame, box);
      if ((found.size() < handJointCount) || (averageConfidence(found) < lostQuality))
      {
         return;
      }
      if (lengthOf(found.front().position - body[wristOf(hand)].position) > crop->side * wristAgreement)
      {
         return;
      }
      const auto fingers = std::span(found).subspan(1, fingerJointsPerHand);
      std::ranges::copy(fingers, body.joints.begin() + static_cast<int>(fingerJoint(hand, Finger::Thumb, 0)));
   }

   SimccModel _body;
   std::optional<SimccModel> _hands;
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

std::optional<std::string> missingFingerTracking()
{
   if (const auto missing = missingPoseTracking())
   {
      return missing;
   }
   const std::filesystem::path model = handModelFile();
   if (!std::filesystem::is_regular_file(model))
   {
      return "The hand model is missing: " + model.string() + ". It comes with Kinetik: unpack Kinetik again to get it back.";
   }
   return std::nullopt;
}

std::expected<std::unique_ptr<PoseDetector>, std::string> createPoseDetector(FingerTracking fingers)
{
   if (const auto missing = missingPoseTracking())
   {
      return std::unexpected(*missing);
   }
   try
   {
      SimccModel body(loadSession(modelFile()), bodyInputWidth, bodyInputHeight);
      std::optional<SimccModel> hands;
      if ((fingers == FingerTracking::On) && !missingFingerTracking())
      {
         hands.emplace(loadSession(handModelFile()), handInputSide, handInputSide);
      }
      return std::make_unique<RtmPoseDetector>(std::move(body), std::move(hands));
   }
   catch (const Ort::Exception& error)
   {
      return std::unexpected(std::string("The pose model could not be loaded: ") + error.what());
   }
}
