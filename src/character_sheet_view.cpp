#include "character_sheet_view.hpp"
#include <algorithm>

namespace app_ui {
using namespace dusk;
using namespace dusk::ui;
bool CharacterSheetView::build(const JsonDocument &theme) {
  if (const auto font = theme.fonts.find("quest-sheet"); font != theme.fonts.end()) {
    auto &texts = gpu_.renderer().texts();
    fieldAtlas_ = texts.getAtlasId("character-sheet-fields");
    if (fieldAtlas_ == INVALID_FONT_ATLAS)
      fieldAtlas_ = texts.createAtlas("character-sheet-fields", font->second);
    if (fieldAtlas_ == INVALID_FONT_ATLAS)
      return false;
  }
  view_ = ui_.createView("Character Sheet");
  auto root = ui_.rootContainer(view_);
  viewerViews_.game = view_;
  viewerViews_.gameWorkspace = ui_.createContainer(1248, 714);
  viewerViews_.tabletopElements = ui_.createContainer(1248, 714);
  bool ok = bool(ui_.addInnerContainer(root, viewerViews_.gameWorkspace,
                                       {16, 70, 1248, 714}));
  ok &= bool(ui_.addInnerContainer(viewerViews_.gameWorkspace,
                                   viewerViews_.tabletopElements,
                                   {0, 0, 1248, 714}));
  ui_.setFollowParentResize(viewerViews_.tabletopElements, true);
  back_ = ui_.createButton("Back", CloseCharacterSheet);
  save_ = ui_.createButton("Save", SaveCharacterValues);
  for (auto button : {back_, save_})
    ui_.setButtonStyle(button, theme.styles.at("button").at("default"));
  ok &= bool(ui_.addButton(root, back_, Layer::Inner, {16, 16, 120, 38}));
  ok &= bool(ui_.addButton(root, save_, Layer::Inner, {560, 746, 160, 38}));
  title_ = ui_.createLabel("Character Sheet");
  ui_.setLabelStyle(title_, theme.styles.at("label").at("title"));
  ok &= bool(ui_.addLabel(root, title_, Layer::Inner, {154, 16, 480, 38}));
  status_ = ui_.createLabel("");
  ui_.setLabelStyle(status_, theme.styles.at("label").at("default"));
  ok &= bool(ui_.addLabel(root, status_, Layer::Inner, {640, 16, 624, 38}));
  auto input = *ui_.style(theme.styles.at("input").at("default"));
  input.backgroundType = BackgroundType::SolidColor;
  input.normal = input.hover = input.pressed = input.focused =
      Color(1, 1, 1, .8f);
  input.text = Color::black();
  inputStyle_ = ui_.createStyle(input);
  checkboxStyle_ = theme.styles.at("checkbox").at("default");
  ok &= viewer_.build(theme, true);
  built_ = ok;
  resize(width_, height_);
  return ok;
}
void CharacterSheetView::resize(float width, float height) {
  width_ = width;
  height_ = height;
  if (!built_)
    return;
  const float w = std::max(1.f, width - 32), h = std::max(1.f, height - 126);
  ui_.setContainerSize(viewerViews_.gameWorkspace, w, h);
  ui_.setPlacement(ui_.container(viewerViews_.gameWorkspace)->placement,
                   {16, 70, w, h});
  ui_.setContainerSize(viewerViews_.pdfPageModal, width, height);
  ui_.setPlacement(ui_.container(viewerViews_.pdfPageModal)->placement,
                   {0, 0, width, height, Alignment::Start, Alignment::Start,
                    viewerViews_.pdfPageModalOpen});
  ui_.setPlacement(ui_.label(status_)->placement,
                   {640, 16, std::max(1.f, width - 656), 38});
  modal();
  if (active()) {
    ui_.update();
    viewer_.poll();
    layoutFields();
  }
}
void CharacterSheetView::clearFields() {
  if (ui_.container(fieldsLayer_))
    ui_.destroyContainer(fieldsLayer_);
  fieldsLayer_ = {};
  groups_.clear();
  fields_.clear();
  shownPage_ = 0;
}
void CharacterSheetView::reset() {
  if (!built_)
    return;
  clearFields();
  viewer_.reset();
  sheet_ = {};
  changes_.clear();
  player_.clear();
  campaign_.clear();
  saving_ = false;
  modal();
}
void CharacterSheetView::open(std::string player) {
  if (!session_.inCampaign() || !session_.campaign() ||
      session_.syncingAssets())
    return;
  const auto *record = vtt::findCharacter(session_.characters(), player);
  if (!record ||
      (session_.mode() != vtt::Mode::DM &&
       record != vtt::findCharacter(session_.characters(), session_.name())))
    return;
  const auto *sheet = vtt::findSheet(session_.characters(), record->sheet);
  if (!sheet)
    return;
  auto saved = *sheet;
  reset();
  sheet_ = std::move(saved);
  playerView_ = session_.mode() == vtt::Mode::Player;
  player_ = std::move(player);
  campaign_ = session_.campaign()->directory;
  revision_ = session_.characterRevision();
  ui_.setLabelText(title_, player_ + " - " + sheet_.name);
  ui_.setLabelText(status_, "Fill in the sheet, then click Save below it.");
  ui_.changeView(view_);
  resize(width_, height_);
  viewer_.poll();
  viewer_.openDocument(sheet_.pdf);
}
void CharacterSheetView::close() {
  // Only Save submits values; leaving the view discards its local draft.
  reset();
  ui_.changeView(views_.game);
}
const vtt::CharacterField *CharacterSheetView::field(uint32_t id) const {
  for (const auto &f : sheet_.fields)
    if (f.id == id)
      return &f;
  return nullptr;
}
std::string CharacterSheetView::value(const vtt::CharacterField &f) const {
  if (auto it = changes_.find(f.id); it != changes_.end())
    return it->second;
  return vtt::characterValue(
      sheet_, vtt::findCharacter(session_.characters(), player_), f);
}
void CharacterSheetView::rebuildFields() {
  clearFields();
  if (!viewer_.pageReady())
    return;
  shownPage_ = viewer_.page();
  const auto paper = ui_.container(viewer_.tabletopElement());
  const float w = paper->width, h = paper->height;
  fieldsLayer_ = ui_.createContainer(w, h);
  ui_.addInnerContainer(viewer_.tabletopElement(), fieldsLayer_, {0, 0, w, h});
  size_t count = 0;
  for (const auto &f : sheet_.fields)
    if (f.page == shownPage_) {
      if (count++ % INNER_BUFFER_SIZE == 0) {
        auto group = ui_.createContainer(w, h);
        ui_.addInnerContainer(fieldsLayer_, group, {0, 0, w, h});
        groups_.push_back(group);
      }
      const float fw = float(f.width * w), fh = float(f.height * h);
      auto box = ui_.createContainer(fw, fh);
      ui_.addInnerContainer(groups_.back(), box,
                            {float(f.x * w), float(f.y * h), fw, fh});
      FieldUI row{f.id, box};
      if (f.kind == vtt::CharacterFieldKind::Text) {
        row.input = ui_.createInput("", EditCharacterValue);
        ui_.setInputStyle(row.input, inputStyle_);
        ui_.setInputAutoFit(row.input, true);
        ui_.setInputFontAtlas(row.input, fieldAtlas_);
        ui_.setInputText(row.input, value(f));
        ui_.addInput(box, row.input, Layer::Inner, {0, 0, fw, fh});
        ui_.addHint(row.input, f.name);
      } else {
        row.checkbox =
            ui_.createCheckbox(value(f) == "true", EditCharacterValue);
        ui_.setCheckboxStyle(row.checkbox, checkboxStyle_);
        ui_.addCheckbox(box, row.checkbox, Layer::Inner, {0, 0, fw, fh});
        ui_.addHint(row.checkbox, f.name);
      }
      fields_.push_back(row);
    }
  modal();
}
void CharacterSheetView::layoutFields() {
  if (!built_)
    return;
  if (ui_.container(fieldsLayer_) && viewer_.pageReady()) {
    const auto *paper = ui_.container(viewer_.tabletopElement());
    const float w = paper->width, h = paper->height;
    const auto size = [&](ContainerId id, float width, float height) {
      if (ui_.container(id)->width != width ||
          ui_.container(id)->height != height)
        ui_.setContainerSize(id, width, height);
    };
    size(fieldsLayer_, w, h);
    for (auto group : groups_)
      size(group, w, h);
    for (const auto &row : fields_)
      if (const auto *f = field(row.id)) {
        const float fw = float(f->width * w), fh = float(f->height * h);
        const auto box = ui_.container(row.box)->placement;
        auto p = ui_.element(box)->placement;
        if (p.x != float(f->x * w) || p.y != float(f->y * h) || p.width != fw ||
            p.height != fh)
          ui_.setPlacement(box, {float(f->x * w), float(f->y * h), fw, fh});
        size(row.box, fw, fh);
        const auto e = row.input.valid()
                           ? ui_.input(row.input)->placement
                           : ui_.checkbox(row.checkbox)->placement;
        p = ui_.element(e)->placement;
        if (p.width != fw || p.height != fh)
          ui_.setPlacement(e, {0, 0, fw, fh});
      }
  }
  // Follow the bottom of the paper; keep Save reachable when the paper is
  // zoomed or panned.
  const auto paper = ui_.container(viewer_.tabletopElement())->outer;
  const float x = std::clamp(paper.x + paper.w / 2 - 80, 16.f,
                             std::max(16.f, width_ - 176));
  const float y =
      std::clamp(paper.y + paper.h + 12, 70.f, std::max(70.f, height_ - 54));
  const auto p = ui_.element(ui_.button(save_)->placement)->placement;
  if (p.x != x || p.y != y)
    ui_.setPlacement(ui_.button(save_)->placement, {x, y, 160, 38});
  ui_.setButtonEnabled(save_, viewer_.pageReady() && !saving_ &&
                                  !viewerViews_.pdfPageModalOpen);
}
void CharacterSheetView::capture(FieldUI &row) {
  const auto *f = field(row.id);
  if (!f)
    return;
  auto edited = row.input.valid() ? ui_.input(row.input)->text
                : ui_.checkbox(row.checkbox)->checked ? "true"
                                                      : "false";
  if (edited == value(*f))
    return;
  for (const auto &linked : sheet_.fields)
    if (linked.id == f->id ||
        (f->attribute && linked.attribute == f->attribute))
      changes_[linked.id] = edited;
  ui_.setLabelText(status_, "Unsaved changes");
  updateValues();
}
void CharacterSheetView::updateValues() {
  for (const auto &row : fields_)
    if (const auto *f = field(row.id)) {
      auto text = value(*f);
      if (row.input.valid()) {
        if (ui_.input(row.input)->text != text)
          ui_.setInputText(row.input, text);
      } else if (ui_.checkbox(row.checkbox)->checked != (text == "true"))
        ui_.setCheckboxChecked(row.checkbox, text == "true");
    }
}
void CharacterSheetView::save() {
  if (saving_)
    return;
  for (auto &row : fields_)
    capture(row);
  if (!session_.saveCharacterValues(player_, sheet_.id, changes_)) {
    ui_.setLabelText(status_, session_.error());
    return;
  }
  saving_ = session_.characterSavePending();
  if (!saving_)
    changes_.clear();
  ui_.setLabelText(status_, saving_ ? "Saving..." : "Character sheet saved.");
  modal();
}
void CharacterSheetView::modal() {
  const bool enabled = !viewerViews_.pdfPageModalOpen;
  ui_.setEnabled(ui_.container(viewerViews_.gameWorkspace)->placement, enabled);
  ui_.setButtonEnabled(back_, enabled);
  ui_.setButtonEnabled(save_, enabled && !saving_ && viewer_.pageReady());
  if (ui_.container(fieldsLayer_))
    ui_.setEnabled(ui_.container(fieldsLayer_)->placement, !saving_);
}
bool CharacterSheetView::action(const UIEvent &event) {
  const bool click =
      event.type == UIEventType::Click || event.type == UIEventType::Submit ||
      event.type == UIEventType::ContextMenuSelected;
  if (click && event.actionId == OpenCharacterSheet) {
    open(session_.name());
    return true;
  }
  if (click && event.actionId == OpenPlayerCharacterSheet) {
    if (event.type == UIEventType::ContextMenuSelected) {
      if (session_.mode() == vtt::Mode::DM && ui_.activeView() == views_.game)
        for (const auto &player : session_.players())
          if (player.id == event.contextId) {
            open(std::string(player.name.view()));
            break;
          }
      return true;
    }
    if (session_.mode() == vtt::Mode::DM && ui_.activeView() == views_.game)
      for (size_t i = 0; i < views_.rosterSheetButtons.size(); ++i)
        if (event.source == componentRef(ComponentType::Button,
                                         views_.rosterSheetButtons[i]) &&
            i < views_.rosterPlayerNames.size()) {
          if (!session_.syncingAssets() &&
              vtt::findCharacter(session_.characters(), views_.rosterPlayerNames[i]))
            open(views_.rosterPlayerNames[i]);
          break;
        }
    return true;
  }
  if (!active())
    return false;
  if (viewerViews_.pdfPageModalOpen || event.actionId == OpenPdfPageDialog) {
    for (auto &row : fields_)
      capture(row);
    viewer_.action(event);
    modal();
    return true;
  }
  if (click && event.actionId == CloseCharacterSheet) {
    close();
    return true;
  }
  if (click && event.actionId == SaveCharacterValues) {
    save();
    return true;
  }
  if (event.actionId == EditCharacterValue && !saving_ &&
      (event.type == UIEventType::ValueChanged ||
       event.type == UIEventType::Submit ||
       event.type == UIEventType::FocusLost))
    for (auto &row : fields_)
      if (event.source ==
          (row.input.valid()
               ? componentRef(ComponentType::Input, row.input)
               : componentRef(ComponentType::Checkbox, row.checkbox))) {
        capture(row);
        break;
      }
  return true;
}
bool CharacterSheetView::escape() {
  if (!active())
    return false;
  if (viewerViews_.pdfPageModalOpen) {
    viewer_.closePageDialog();
    modal();
  } else
    close();
  return true;
}
void CharacterSheetView::pointer(const SDL_Event &event, bool) {
  if (!active() || viewerViews_.pdfPageModalOpen)
    return;
  viewer_.pointer(event);
  if (viewer_.pageReady() && shownPage_ != viewer_.page())
    rebuildFields();
  layoutFields();
}
void CharacterSheetView::poll() {
  if (!built_ || !active())
    return;
  if (!session_.inCampaign() || !session_.campaign() ||
      campaign_ != session_.campaign()->directory) {
    reset();
    ui_.changeView(playerView_ ? views_.playerLogin : views_.game);
    return;
  }
  if (revision_ != session_.characterRevision()) {
    revision_ = session_.characterRevision();
    const auto *p = vtt::findCharacter(session_.characters(), player_);
    const auto *s =
        p ? vtt::findSheet(session_.characters(), p->sheet) : nullptr;
    if (!s) {
      close();
      return;
    }
    if (*s != sheet_) {
      const bool documentChanged = s->pdf != sheet_.pdf;
      clearFields();
      sheet_ = *s;
      changes_.clear();
      ui_.setLabelText(title_, player_ + " - " + sheet_.name);
      ui_.setLabelText(
          status_, "Sheet layout updated. Review the fields before saving.");
      if (documentChanged)
        viewer_.openDocument(sheet_.pdf);
    }
    updateValues();
  }
  if (saving_ && !session_.characterSavePending()) {
    saving_ = false;
    if (session_.characterSaveSucceeded())
      changes_.clear();
    ui_.setLabelText(status_, session_.characterSaveSucceeded()
                                  ? "Character sheet saved."
                                  : session_.error());
    updateValues();
    modal();
  }
  viewer_.poll();
  if (viewer_.pageReady() && shownPage_ != viewer_.page())
    rebuildFields();
  layoutFields();
  ui_.update();
}
} // namespace app_ui
