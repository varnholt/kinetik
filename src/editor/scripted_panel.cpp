#include "editor/scripted_panel.h"

#include "core/image.h"
#include "editor/editor.h"
#include "editor/editor_plugins.h"
#include "editor/widgets.h"

// The plugin widgets with the editor's own ImGui look.
class ImGuiPanelUi : public PanelUi
{
public:
   explicit ImGuiPanelUi(ScriptedPanel& panel) : _panel(panel)
   {
   }

   void label(const std::string& text) override
   {
      ImGui::TextWrapped("%s", text.c_str());
   }

   bool button(const std::string& text) override
   {
      return ImGui::Button(text.c_str());
   }

   bool slider(const std::string& label, double& value, double min, double max) override
   {
      return ImGui::SliderScalar(label.c_str(), ImGuiDataType_Double, &value, &min, &max);
   }

   bool checkbox(const std::string& label, bool& value) override
   {
      return ImGui::Checkbox(label.c_str(), &value);
   }

   bool textField(const std::string& label, std::string& text) override
   {
      ImGui::TextUnformatted(label.c_str());
      ImGui::SameLine();
      const std::string before = text;
      ui::inputText(("##" + label).c_str(), text);
      return text != before;
   }

   void image(const std::filesystem::path& file, double width) override
   {
      const std::string key = file.string();
      auto it = _panel._images.find(key);
      if (it == _panel._images.end())
      {
         Texture texture;
         if (const auto png = loadPng(file))
         {
            texture.upload(*png);
         }
         it = _panel._images.emplace(key, std::move(texture)).first;
      }
      const Texture& texture = it->second;
      if (texture.width() == 0)
      {
         ImGui::TextDisabled("No image %s", key.c_str());
         return;
      }
      const float shownWidth = (width > 0) ? static_cast<float>(width) : static_cast<float>(texture.width());
      const float shownHeight = shownWidth * static_cast<float>(texture.height()) / static_cast<float>(texture.width());
      ImGui::Image(texture.id(), {shownWidth, shownHeight});
   }

private:
   ScriptedPanel& _panel;
};

void ScriptedPanel::draw(Editor& editor)
{
   if (editor.plugins().findPanel(_title) == nullptr)
   {
      return;
   }
   if (ImGui::Begin(_title.c_str()))
   {
      ImGuiPanelUi ui(*this);
      editor.plugins().drawPanel(_title, ui);
   }
   ImGui::End();
}
