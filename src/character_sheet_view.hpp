#pragma once
#include "pdf_library.hpp"

namespace app_ui {
// Filling a saved sheet is deliberately independent of the GM's layout editor.
class CharacterSheetView {
public:
  CharacterSheetView(vtt::Session &session, dusk::ui::UIContext &ui,
                     Views &views, dusk::GraphicsContext &gpu)
      : session_(session), ui_(ui), views_(views), gpu_(gpu),
        viewer_(session, ui, viewerViews_, gpu) {}
  bool build(const dusk::ui::JsonDocument &theme);
  bool active() const { return ui_.activeView() == view_; }
  bool action(const dusk::ui::UIEvent &event);
  bool escape();
  void pointer(const SDL_Event &event, bool consumed);
  void poll();
  void resize(float width, float height);
  void reset();
  dusk::ui::ViewId view() const { return view_; }
  PdfLibrary &viewer() { return viewer_; }
  std::string_view player() const { return player_; }

private:
  struct FieldUI {
    uint32_t id;
    dusk::ui::ContainerId box;
    dusk::ui::InputId input;
    dusk::ui::CheckboxId checkbox;
  };
  void open(std::string player);
  void close();
  void clearFields();
  void rebuildFields();
  void layoutFields();
  void capture(FieldUI &);
  void updateValues();
  void save();
  void modal();
  std::string value(const vtt::CharacterField &) const;
  const vtt::CharacterField *field(uint32_t id) const;
  vtt::Session &session_;
  dusk::ui::UIContext &ui_;
  Views &views_;
  dusk::GraphicsContext &gpu_;
  dusk::FontAtlasId fieldAtlas_ = dusk::INVALID_FONT_ATLAS;
  Views viewerViews_;
  PdfLibrary viewer_;
  dusk::ui::ViewId view_;
  dusk::ui::ButtonId back_, save_;
  dusk::ui::LabelId title_, status_;
  dusk::ui::StyleId inputStyle_, checkboxStyle_;
  dusk::ui::ContainerId fieldsLayer_;
  std::vector<dusk::ui::ContainerId> groups_;
  std::vector<FieldUI> fields_;
  vtt::CharacterSheet sheet_;
  std::map<uint32_t, std::string> changes_;
  std::string player_;
  std::filesystem::path campaign_;
  uint64_t revision_ = 0;
  unsigned shownPage_ = 0;
  bool built_ = false, saving_ = false, playerView_ = false;
  float width_ = 1280, height_ = 800;
};
} // namespace app_ui
