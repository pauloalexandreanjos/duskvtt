#pragma once
#include "pdf_library.hpp"
namespace app_ui {
class CharacterSheetBuilder {
public:
  CharacterSheetBuilder(vtt::Session &session, dusk::ui::UIContext &ui,
                        Views &views, dusk::GraphicsContext &gpu)
      : session_(session), ui_(ui), views_(views), gpu_(gpu),
        viewer_(session, ui, viewerViews_, gpu) {}
  bool build(const dusk::ui::JsonDocument &theme);
  bool active() const { return ui_.activeView() == view_; }
  bool action(const dusk::ui::UIEvent &);
  bool escape();
  void pointer(const SDL_Event &, bool consumed);
  void poll();
  void resize(float width, float height);
  void reset();
  dusk::ui::ViewId view() const { return view_; }
  PdfLibrary &viewer() { return viewer_; }
  const vtt::CharacterSheet &draft() const { return draft_; }

private:
  struct FieldUI {
    uint32_t id;
    dusk::ui::ContainerId box;
  };
  void open();
  void close();
  void refreshChoices();
  void loadSheet();
  void refreshAttributes();
  void attributeWindows();
  void openAttributeModal();
  void loadPdf();
  bool save();
  void selectField(uint32_t);
  void rebuildFields();
  void layoutFields();
  void clearFields();
  void captureField(uint32_t);
  void message(std::string text);
  void combo(dusk::ui::ComboId &, uint32_t action, dusk::ui::ContainerId row,
             std::vector<std::string> items, float y = 26);
  vtt::CharacterField *field(uint32_t);
  vtt::Session &session_;
  dusk::ui::UIContext &ui_;
  Views &views_;
  dusk::GraphicsContext &gpu_;
  Views viewerViews_;
  PdfLibrary viewer_;
  dusk::ui::ViewId view_;
  dusk::ui::ContainerId sidebar_, fieldProperties_, fieldsLayer_, ghost_,
      attributesOverlay_, attributesWindow_, attributesList_, attributeModal_,
      attributeDialog_;
  std::vector<dusk::ui::ContainerId> attributeGroups_;
  std::vector<dusk::ui::ContainerId> fieldGroups_;
  dusk::ui::ContainerId pdfRow_, fieldRow_, linkRow_;
  dusk::ui::ComboId pdfChoice_, fieldChoice_, linkChoice_;
  dusk::ui::InputId fieldName_, fieldDefault_, attributeName_,
      attributeDefault_;
  dusk::ui::LabelId status_, modeLabel_, attributeError_;
  dusk::ui::ButtonId deleteAttribute_;
  std::vector<std::pair<uint32_t, dusk::ui::ButtonId>> attributeButtons_;
  dusk::ui::ElementId backElement_;
  std::string statusMessage_;
  dusk::ui::StyleId buttonStyle_, inputStyle_, labelStyle_, comboStyle_,
      fieldStyle_, selectedStyle_, fieldCaptionStyle_, track_, thumb_;
  dusk::FontId font_ = dusk::INVALID_FONT;
  vtt::CharacterSheet draft_;
  std::vector<uint32_t> fieldIds_, attributeIds_;
  std::vector<std::string> pdfPaths_;
  std::vector<FieldUI> fieldUi_;
  uint32_t selected_ = 0, dragField_ = 0;
  uint32_t selectedAttribute_ = 0;
  unsigned shownPage_ = 0;
  uint64_t dataRevision_ = 0;
  std::filesystem::path campaign_;
  vtt::Point start_;
  vtt::CharacterFieldKind placingKind_ = vtt::CharacterFieldKind::Text;
  bool placing_ = false, drawing_ = false, built_ = false;
  bool attributesOpen_ = false, attributeModalOpen_ = false;
  float width_ = 1280, height_ = 800, controlsWidth_ = 280;
};
} // namespace app_ui
