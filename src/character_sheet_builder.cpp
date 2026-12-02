#include "character_sheet_builder.hpp"
#include <algorithm>
#include <sstream>

namespace app_ui {
using namespace dusk;
using namespace dusk::ui;
namespace {
template <class T> uint32_t nextId(const std::vector<T> &items) {
  uint32_t id = 0;
  for (const auto &item : items) {
    if (item.id == UINT32_MAX)
      return 0;
    id = std::max(id, item.id);
  }
  return id + 1;
}
bool inside(Rect r, float x, float y) {
  return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}
} // namespace
bool CharacterSheetBuilder::build(const JsonDocument &theme) {
  buttonStyle_ = theme.styles.at("button").at("default");
  inputStyle_ = theme.styles.at("input").at("default");
  labelStyle_ = theme.styles.at("label").at("default");
  comboStyle_ = theme.styles.at("combo").at("default");
  track_ = theme.styles.at("scrollbar").at("track");
  thumb_ = theme.styles.at("scrollbar").at("thumb");
  font_ = theme.defaultFont;
  Style box;
  box.backgroundType = BackgroundType::SolidColor;
  box.backgroundColor = Color(.1f, .35f, .65f, .5f);
  fieldStyle_ = ui_.createStyle(box);
  box.backgroundColor = Color(.8f, .5f, .05f, .6f);
  selectedStyle_ = ui_.createStyle(box);
  box.backgroundColor = Color(.15f, .15f, .15f, .7f);
  fieldCaptionStyle_ = ui_.createStyle(box);
  view_ = ui_.createView("Character Sheet Builder");
  const auto root = ui_.rootContainer(view_);
  viewerViews_.game = view_;
  viewerViews_.gameWorkspace = ui_.createContainer(914, 714);
  if (!ui_.addInnerContainer(root, viewerViews_.gameWorkspace,
                             {350, 70, 914, 714}))
    return false;
  viewerViews_.tabletopElements = ui_.createContainer(914, 714);
  if (!ui_.addInnerContainer(viewerViews_.gameWorkspace,
                             viewerViews_.tabletopElements, {0, 0, 914, 714}))
    return false;
  ui_.setFollowParentResize(viewerViews_.tabletopElements, true);
  auto panel = [&](ContainerId &id, const char *title) {
    id = ui_.createContainer(318, 714);
    if (!ui_.addInnerContainer(root, id, {16, 70, 318, 714}))
      return false;
    ui_.setContainerStyle(id, theme.styles.at("window").at("default-window"));
    ui_.setMargins(id, {44, 12, 12, 12});
    ui_.setScrollable(id, true);
    ui_.setHitBackground(id, true);
    ui_.setScrollbarStyles(id, track_, thumb_);
    return bool(createWindowHeader(ui_, theme, id, title));
  };
  if (!panel(sidebar_, "Character sheet") ||
      !panel(fieldProperties_, "Field properties"))
    return false;
  auto back = ui_.createButton("Back", CloseCharacterBuilder);
  ui_.setButtonStyle(back, buttonStyle_);
  if (!ui_.addButton(root, back, Layer::Inner, {16, 16, 120, 38}))
    return false;
  backElement_ = ui_.button(back)->placement;
  modeLabel_ = ui_.createLabel("Character Sheet Builder");
  ui_.setLabelStyle(modeLabel_, theme.styles.at("label").at("title"));
  if (!ui_.addLabel(root, modeLabel_, Layer::Inner, {154, 16, 400, 36}))
    return false;
  status_ = ui_.createLabel("");
  ui_.setLabelStyle(status_, theme.styles.at("label").at("error"));
  if (!ui_.addLabel(root, status_, Layer::Inner, {560, 8, 704, 56}))
    return false;
  float y = 0;
  ContainerId controls = sidebar_;
  auto row = [&](float h) {
    const auto id = ui_.createContainer(controlsWidth_, h);
    if (!ui_.addInnerContainer(controls, id, {0, y, controlsWidth_, h}))
      return ContainerId{};
    y += h + 8;
    return id;
  };
  auto label = [&](ContainerId parent, std::string text) {
    auto id = ui_.createLabel(std::move(text));
    ui_.setLabelStyle(id, labelStyle_);
    ui_.addLabel(parent, id, Layer::Inner, {0, 0, controlsWidth_, 24});
  };
  auto input = [&](std::string text) {
    auto parent = row(62);
    label(parent, text);
    auto id = ui_.createInput(text);
    ui_.setInputStyle(id, inputStyle_);
    ui_.addInput(parent, id, Layer::Inner, {0, 26, controlsWidth_, 36});
    return id;
  };
  auto button = [&](std::string text, uint32_t action) {
    auto parent = row(36);
    auto id = ui_.createButton(text, action);
    ui_.setButtonStyle(id, buttonStyle_);
    ui_.addButton(parent, id, Layer::Inner, {0, 0, controlsWidth_, 36});
    return id;
  };
  auto choice = [&](std::string title, ComboId &id, uint32_t action) {
    auto parent = row(62);
    label(parent, title);
    combo(id, action, parent, {"Choose..."});
    return parent;
  };
  pdfRow_ = choice("Imported PDF", pdfChoice_, ChooseCharacterPdf);
  button("Save Character Sheet", SaveCharacterTemplate);
  auto add = button("Draw Text Field", AddCharacterText);
  ui_.addHint(add, "Click and drag on the PDF to draw a field. Drag existing "
                   "fields to move; drag their edges to resize.");
  button("Draw Checkbox", AddCharacterCheckbox);
  button("Campaign Attributes", OpenCampaignAttributes);
  controls = fieldProperties_;
  y = 0;
  fieldRow_ = choice("Selected field", fieldChoice_, SelectCharacterField);
  fieldName_ = input("Field name");
  fieldDefault_ = input("Default field value");
  ui_.addHint(fieldDefault_, "Linked fields share their attribute's default. "
                             "Checkboxes accept true or false.");
  linkRow_ = choice("Linked attribute", linkChoice_, SelectCharacterAttribute);
  button("Apply Field", ApplyCharacterField);
  button("Delete Selected Field", DeleteCharacterField);
  if (!viewer_.build(theme, true))
    return false;
  // These overlays are added last so they intercept clicks above the PDF.
  Style backdrop;
  backdrop.backgroundType = BackgroundType::SolidColor;
  backdrop.backgroundColor = Color(0, 0, 0, .5f);
  const auto backdropStyle = ui_.createStyle(backdrop);
  auto overlay = [&](ContainerId &id) {
    id = ui_.createContainer(width_, height_);
    return bool(ui_.addInnerContainer(root, id,
                                      {0, 0, width_, height_, Alignment::Start,
                                       Alignment::Start, false})) &&
           ui_.setContainerStyle(id, backdropStyle) &&
           ui_.setHitBackground(id, true);
  };
  auto window = [&](ContainerId parent, ContainerId &id, float w, float h,
                    const char *title) {
    id = ui_.createContainer(w, h);
    ui_.addInnerContainer(parent, id,
                          {0, 0, w, h, Alignment::Center, Alignment::Center});
    ui_.setContainerStyle(id, theme.styles.at("window").at("default-window"));
    ui_.setHitBackground(id, true);
    return bool(createWindowHeader(ui_, theme, id, title));
  };
  auto dialogButton = [&](ContainerId parent, const char *text, uint32_t action,
                          Placement placement) {
    auto id = ui_.createButton(text, action);
    ui_.setButtonStyle(id, buttonStyle_);
    ui_.addButton(parent, id, Layer::Outer, placement);
    return id;
  };
  if (!overlay(attributesOverlay_) || !overlay(attributeModal_))
    return false;
  if (!window(attributesOverlay_, attributesWindow_, 560, 500,
               "Campaign Attributes"))
    return false;
  attributesList_ = ui_.createContainer(512, 326);
  ui_.addInnerContainer(attributesWindow_, attributesList_, {24, 54, 512, 326});
  ui_.setScrollable(attributesList_, true);
  ui_.setHitBackground(attributesList_, true);
  ui_.setScrollbarStyles(attributesList_, track_, thumb_);
  dialogButton(attributesWindow_, "New Attribute", OpenCreateAttribute,
               {24, 396, 244, 36});
  deleteAttribute_ =
      dialogButton(attributesWindow_, "Delete Attribute",
                   DeleteCharacterAttribute, {284, 396, 252, 36});
  dialogButton(attributesWindow_, "Close", CloseCampaignAttributes,
               {178, 448, 204, 36});
  if (!window(attributeModal_, attributeDialog_, 480, 340, "New Attribute"))
    return false;
  auto modalInput = [&](const char *text, float top) {
    auto label = ui_.createLabel(text);
    ui_.setLabelStyle(label, labelStyle_);
    ui_.addLabel(attributeDialog_, label, Layer::Outer, {24, top, 432, 24});
    auto id = ui_.createInput(text, AddCharacterAttribute);
    ui_.setInputStyle(id, inputStyle_);
    ui_.addInput(attributeDialog_, id, Layer::Outer, {24, top + 26, 432, 36});
    return id;
  };
  attributeName_ = modalInput("Attribute name", 52);
  attributeDefault_ = modalInput("Default attribute value", 126);
  attributeError_ = ui_.createLabel("");
  ui_.setLabelStyle(attributeError_, theme.styles.at("label").at("error"));
  ui_.addLabel(attributeDialog_, attributeError_, Layer::Outer,
               {24, 206, 432, 62});
  dialogButton(attributeDialog_, "Cancel", CancelCreateAttribute,
               {24, 284, 204, 36});
  dialogButton(attributeDialog_, "Create", AddCharacterAttribute,
               {252, 284, 204, 36});
  built_ = true;
  resize(width_, height_);
  return true;
}
void CharacterSheetBuilder::combo(ComboId &id, uint32_t action, ContainerId row,
                                  std::vector<std::string> items, float y) {
  if (items.empty())
    items.push_back("None");
  if (ui_.combo(id) && ui_.combo(id)->items == items &&
      ui_.combo(id)->selected == 0)
    return;
  if (ui_.combo(id))
    ui_.remove(ui_.combo(id)->placement);
  id = ui_.createCombo(std::move(items), action, 5);
  ui_.setComboStyle(id, comboStyle_);
  ui_.setComboFont(id, font_);
  ui_.setComboScrollbarStyles(id, track_, thumb_);
  ui_.addCombo(row, id, Layer::Inner, {0, y, controlsWidth_, 36});
}
void CharacterSheetBuilder::message(std::string text) {
  statusMessage_ = text;
  const float width =
      ui_.element(ui_.label(status_)->placement)->placement.width;
  std::istringstream words(text);
  std::string word, line, wrapped;
  while (words >> word) {
    const auto next = line.empty() ? word : line + " " + word;
    float measured = gpu_.renderer().measureTextGlyphs(next).w;
    if (measured <= 0)
      measured = next.size() * 8.f;
    if (!line.empty() && measured > width) {
      wrapped += line + '\n';
      line = word;
    } else
      line = next;
  }
  wrapped += line;
  if (ui_.label(status_)->text != wrapped)
    ui_.setLabelText(status_, std::move(wrapped));
}
void CharacterSheetBuilder::attributeWindows() {
  if (!built_)
    return;
  for (const auto overlay : {attributesOverlay_, attributeModal_}) {
    ui_.setContainerSize(overlay, width_, height_);
    ui_.setPlacement(ui_.container(overlay)->placement,
                     {0, 0, width_, height_, Alignment::Start, Alignment::Start,
                      overlay == attributesOverlay_ ? attributesOpen_
                                                    : attributeModalOpen_});
  }
  const bool enabled = !attributesOpen_ && !viewerViews_.pdfPageModalOpen;
  for (const auto panel :
       {sidebar_, fieldProperties_, viewerViews_.gameWorkspace})
    ui_.setEnabled(ui_.container(panel)->placement, enabled);
  ui_.setEnabled(backElement_, enabled);
  ui_.setEnabled(ui_.container(attributesOverlay_)->placement,
                 !attributeModalOpen_);
}
void CharacterSheetBuilder::refreshAttributes() {
  const auto scroll = ui_.container(attributesList_)->scrollY;
  for (const auto group : attributeGroups_)
    ui_.destroyContainer(group);
  attributeGroups_.clear();
  attributeButtons_.clear();
  for (size_t i = 0; i < draft_.attributes.size(); ++i) {
    if (i % 8 == 0) {
      const float height =
          float(std::min(size_t(8), draft_.attributes.size() - i) * 44);
      const auto group = ui_.createContainer(490, height);
      ui_.addInnerContainer(attributesList_, group,
                            {0, float(i * 44), 490, height});
      attributeGroups_.push_back(group);
    }
    const auto &attribute = draft_.attributes[i];
    const auto button =
        ui_.createButton(attribute.name, SelectCampaignAttribute);
    ui_.setButtonStyle(button, attribute.id == selectedAttribute_
                                   ? selectedStyle_
                                   : buttonStyle_);
    ui_.addButton(attributeGroups_.back(), button, Layer::Inner,
                  {0, float((i % 8) * 44), 490, 36});
    ui_.addHint(button, "Default: " + attribute.defaultValue +
                            ". Click to select its linked field.");
    attributeButtons_.push_back({attribute.id, button});
  }
  ui_.setButtonEnabled(deleteAttribute_, selectedAttribute_ != 0);
  ui_.setScroll(attributesList_, 0, scroll);
}
void CharacterSheetBuilder::openAttributeModal() {
  if (!attributesOpen_)
    return;
  ui_.setInputText(attributeName_, "");
  ui_.setInputText(attributeDefault_, "");
  ui_.setLabelText(attributeError_, "");
  attributeModalOpen_ = true;
  attributeWindows();
}
void CharacterSheetBuilder::resize(float width, float height) {
  width_ = width;
  height_ = height;
  if (!built_)
    return;
  const float panelWidth = std::clamp(width * .25f, 250.f, 318.f);
  controlsWidth_ = panelWidth - 38;
  const float left = panelWidth + 32;
  const float w = std::max(1.f, width - 2 * panelWidth - 64),
              h = std::max(1.f, height - 86);
  ui_.setContainerSize(viewerViews_.gameWorkspace, w, h);
  ui_.setPlacement(ui_.container(viewerViews_.gameWorkspace)->placement,
                   {left, 70, w, h, Alignment::Start, Alignment::Start, true,
                    !viewerViews_.pdfPageModalOpen});
  const auto panel = [&](ContainerId id, float x, float y, float height) {
    ui_.setContainerSize(id, panelWidth, height);
    ui_.setPlacement(ui_.container(id)->placement,
                     {x, y, panelWidth, height, Alignment::Start,
                      Alignment::Start, true, !viewerViews_.pdfPageModalOpen});
    // Rows and their controls share a width; leave room for each panel's
    // scrollbar.
    const auto children = *ui_.container(id);
    for (size_t i = 0; i < children.innerCount; ++i) {
      const auto ref = ui_.element(children.innerElements[i])->component;
      if (ref.type != ComponentType::Container)
        continue;
      const ContainerId row{ref.index, ref.generation};
      ui_.setContainerSize(row, controlsWidth_, ui_.container(row)->height);
      const auto content = *ui_.container(row);
      for (size_t j = 0; j < content.innerCount; ++j) {
        const auto element = content.innerElements[j];
        auto p = ui_.element(element)->placement;
        p.width = controlsWidth_;
        ui_.setPlacement(element, p);
      }
    }
    for (size_t i = 0; i < children.outerCount; ++i) {
      const auto element = children.outerElements[i];
      auto p = ui_.element(element)->placement;
      p.width = windowTitlePlacement(panelWidth).width;
      ui_.setPlacement(element, p);
    }
  };
  panel(sidebar_, 16, 70, h);
  panel(fieldProperties_, width - panelWidth - 16, 70, h);
  ui_.setContainerSize(viewerViews_.pdfPageModal, width, height);
  ui_.setPlacement(ui_.container(viewerViews_.pdfPageModal)->placement,
                   {0, 0, width, height, Alignment::Start, Alignment::Start,
                    viewerViews_.pdfPageModalOpen});
  auto status = ui_.element(ui_.label(status_)->placement)->placement;
  status.x = 560;
  status.width = std::max(1.f, width - status.x - 16);
  ui_.setPlacement(ui_.label(status_)->placement, status);
  message(statusMessage_);
  attributeWindows();
  if (active()) {
    ui_.update();
    viewer_.poll();
    layoutFields();
  }
}
void CharacterSheetBuilder::clearFields() {
  if (ui_.container(fieldsLayer_))
    ui_.destroyContainer(fieldsLayer_);
  fieldsLayer_ = {};
  ghost_ = {};
  fieldGroups_.clear();
  fieldUi_.clear();
  shownPage_ = 0;
  dragField_ = 0;
}
void CharacterSheetBuilder::reset() {
  if (!built_)
    return;
  clearFields();
  viewer_.reset();
  attributesOpen_ = attributeModalOpen_ = false;
  selectedAttribute_ = 0;
  attributeWindows();
  draft_ = {};
  selected_ = 0;
  placing_ = drawing_ = false;
  campaign_.clear();
  SDL_CaptureMouse(false);
}
void CharacterSheetBuilder::close() {
  reset();
  ui_.changeView(views_.game);
}
void CharacterSheetBuilder::open() {
  if (!session_.inCampaign() || !session_.campaign() ||
      session_.syncingAssets() || session_.mode() != vtt::Mode::DM)
    return;
  // A continued campaign has no asset inventory until Library or the server
  // refreshes it. The builder must also work before either has been opened.
  if (!session_.refreshAssets())
    return;
  reset();
  campaign_ = session_.campaign()->directory;
  ui_.changeView(view_);
  resize(width_, height_);
  viewer_.poll();
  message("Configure the layout and defaults. Player values are edited in "
          "their sheets.");
  loadSheet();
  dataRevision_ = session_.characterRevision();
}
void CharacterSheetBuilder::loadSheet() {
  clearFields();
  viewer_.reset();
  viewer_.poll();
  const auto &sheets = session_.characters().sheets;
  const auto *sheet = sheets.empty() ? nullptr : &sheets.front();
  draft_ = sheet ? *sheet : vtt::newCharacterSheet();
  std::string error;
  if (!vtt::ensureAttributeFields(draft_, error))
    message(error);
  selected_ = 0;
  placing_ = drawing_ = false;
  if (!sheet) {
    const auto pdfs = vtt::libraryPdfs(session_.assetFiles());
    if (!pdfs.empty())
      draft_.pdf = pdfs.front().path;
  }
  ui_.setInputText(fieldName_, "");
  refreshChoices();
  loadPdf();
}
void CharacterSheetBuilder::loadPdf() {
  clearFields();
  if (draft_.pdf.empty()) {
    message("Import a PDF in Library, then return to the builder.");
    return;
  }
  const auto pdfs = vtt::libraryPdfs(session_.assetFiles());
  if (std::none_of(pdfs.begin(), pdfs.end(),
                   [&](const auto &pdf) { return pdf.path == draft_.pdf; })) {
    message("The sheet PDF is missing from this campaign. Choose an imported "
            "PDF, or restore it through Library.");
    return;
  }
  viewer_.openDocument(draft_.pdf);
}
void CharacterSheetBuilder::refreshChoices() {
  std::vector<std::string> labels;
  pdfPaths_ = {draft_.pdf};
  labels = {draft_.pdf.empty() ? "No imported PDF" : draft_.pdf};
  for (const auto &pdf : vtt::libraryPdfs(session_.assetFiles()))
    if (pdf.path != draft_.pdf) {
      pdfPaths_.push_back(pdf.path);
      labels.push_back(pdf.path);
    }
  combo(pdfChoice_, ChooseCharacterPdf, pdfRow_, labels);
  fieldIds_ = {selected_};
  const auto *selected = field(selected_);
  labels = {selected ? selected->name : "No field selected"};
  for (const auto &f : draft_.fields)
    if (f.id != selected_) {
      fieldIds_.push_back(f.id);
      labels.push_back(f.name + " (page " + std::to_string(f.page) + ")");
    }
  combo(fieldChoice_, SelectCharacterField, fieldRow_, labels);
  const auto linked = selected ? selected->attribute : 0;
  attributeIds_ = {linked};
  labels = {"Unlinked"};
  for (const auto &a : draft_.attributes)
    if (a.id == linked)
      labels[0] = a.name;
  if (linked) {
    attributeIds_.push_back(0);
    labels.push_back("Unlinked");
  }
  for (const auto &a : draft_.attributes)
    if (a.id != linked) {
      attributeIds_.push_back(a.id);
      labels.push_back(a.name);
    }
  combo(linkChoice_, SelectCharacterAttribute, linkRow_, labels);
}
vtt::CharacterField *CharacterSheetBuilder::field(uint32_t id) {
  for (auto &f : draft_.fields)
    if (f.id == id)
      return &f;
  return nullptr;
}
void CharacterSheetBuilder::selectField(uint32_t id) {
  selected_ = id;
  if (const auto *f = field(id)) {
    ui_.setInputText(fieldName_, f->name);
    ui_.setInputText(fieldDefault_, f->defaultValue);
    for (const auto &a : draft_.attributes)
      if (a.id == f->attribute) {
        ui_.setInputText(fieldDefault_, a.defaultValue);
      }
    if (f->page != viewer_.page())
      viewer_.goToPage(f->page);
  }
  refreshChoices();
  for (const auto &row : fieldUi_)
    ui_.setContainerStyle(row.box,
                          row.id == selected_ ? selectedStyle_ : fieldStyle_);
}
bool CharacterSheetBuilder::save() {
  if (draft_.pdf.empty()) {
    message("Choose an imported PDF.");
    return false;
  }
  if (!session_.saveCharacterSheet(draft_)) {
    message(session_.error());
    return false;
  }
  draft_ = session_.characters().sheets.front();
  dataRevision_ = session_.characterRevision();
  refreshChoices();
  message("Character sheet saved.");
  return true;
}
void CharacterSheetBuilder::rebuildFields() {
  clearFields();
  if (!viewer_.pageReady())
    return;
  shownPage_ = viewer_.page();
  const auto paper = ui_.container(viewer_.tabletopElement());
  const float w = paper->width, h = paper->height;
  fieldsLayer_ = ui_.createContainer(w, h);
  // Outer layers let captions extend above a field even at the page's top edge.
  ui_.addOuterContainer(viewer_.tabletopElement(), fieldsLayer_, {0, 0, w, h});
  size_t count = 0;
  for (const auto &f : draft_.fields)
    if (f.page == shownPage_) {
      if (count++ % INNER_BUFFER_SIZE == 0) {
        auto group = ui_.createContainer(w, h);
        ui_.addOuterContainer(fieldsLayer_, group, {0, 0, w, h});
        fieldGroups_.push_back(group);
      }
      auto box = ui_.createContainer(float(f.width * w), float(f.height * h));
      ui_.addOuterContainer(fieldGroups_.back(), box,
                            {float(f.x * w), float(f.y * h), float(f.width * w),
                             float(f.height * h)});
      FieldUI row{f.id, box};
      {
        ui_.setContainerStyle(box,
                              f.id == selected_ ? selectedStyle_ : fieldStyle_);
        ui_.setDraggable(box, true);
        ui_.setResizable(box, true);
        ui_.setHitBackground(box, true);
        ui_.setSizeLimits(box, 8, 8);
        ui_.setDragRegion(box, {0, 0, 0, float(f.height * h)});
        // Keep the full caption readable independently of the field's zoomed
        // size.
        auto textSize = gpu_.renderer().measureTextGlyphs(f.name);
        if (textSize.w <= 0 || textSize.h <= 0)
          textSize = {float(f.name.size()) * 8, 16};
        const float captionWidth = std::ceil(textSize.w) + 12,
                    captionHeight = std::max(24.f, std::ceil(textSize.h) + 8);
        auto caption = ui_.createContainer(captionWidth, captionHeight);
        ui_.setContainerStyle(caption, fieldCaptionStyle_);
        ui_.addOuterContainer(box, caption,
                              {0, -captionHeight - 4, captionWidth,
                               captionHeight, Alignment::Center});
        auto name = ui_.createLabel("");
        ui_.setLabelStyle(name, labelStyle_);
        ui_.setLabelText(name, f.name);
        ui_.setLabelColor(name, Color::white());
        ui_.addLabel(caption, name, Layer::Inner,
                     {0, 0, textSize.w, textSize.h, Alignment::Center,
                      Alignment::Center});
      }
      fieldUi_.push_back(row);
    }
  ghost_ = ui_.createContainer(1, 1);
  ui_.setContainerStyle(ghost_, selectedStyle_);
  ui_.addOuterContainer(
      fieldsLayer_, ghost_,
      {0, 0, 1, 1, Alignment::Start, Alignment::Start, false});
}
void CharacterSheetBuilder::layoutFields() {
  if (!ui_.container(fieldsLayer_) || !viewer_.pageReady())
    return;
  const auto *paper = ui_.container(viewer_.tabletopElement());
  const float w = paper->width, h = paper->height;
  const auto size = [&](ContainerId id, float width, float height) {
    if (ui_.container(id)->width != width ||
        ui_.container(id)->height != height)
      ui_.setContainerSize(id, width, height);
  };
  size(fieldsLayer_, w, h);
  for (auto group : fieldGroups_)
    size(group, w, h);
  for (const auto &row : fieldUi_)
    if (const auto *f = field(row.id)) {
      const float fw = float(f->width * w), fh = float(f->height * h);
      const auto element = ui_.container(row.box)->placement;
      const auto &p = ui_.element(element)->placement;
      if (p.x != float(f->x * w) || p.y != float(f->y * h) || p.width != fw ||
          p.height != fh)
        ui_.setPlacement(element, {float(f->x * w), float(f->y * h), fw, fh});
      size(row.box, fw, fh);
      if (ui_.container(row.box)->dragRegion.h != fh)
        ui_.setDragRegion(row.box, {0, 0, 0, fh});
    }
}
void CharacterSheetBuilder::captureField(uint32_t id) {
  auto *f = field(id);
  if (!f)
    return;
  auto it = std::find_if(fieldUi_.begin(), fieldUi_.end(),
                         [&](auto &r) { return r.id == id; });
  if (it == fieldUi_.end())
    return;
  const auto &p = ui_.element(ui_.container(it->box)->placement)->placement;
  const auto *paper = ui_.container(viewer_.tabletopElement());
  f->width = std::clamp(double(p.width / paper->width), .001, 1.);
  f->height = std::clamp(double(p.height / paper->height), .001, 1.);
  f->x = std::clamp(double(p.x / paper->width), 0., 1. - f->width);
  f->y = std::clamp(double(p.y / paper->height), 0., 1. - f->height);
}
bool CharacterSheetBuilder::action(const UIEvent &event) {
  if (event.actionId == OpenCharacterSheet)
    return false;
  const bool activate =
      event.type == UIEventType::Click || event.type == UIEventType::Submit;
  if (activate && event.actionId == OpenCharacterBuilder) {
    open();
    return true;
  }
  if (!active())
    return false;
  if (attributeModalOpen_ && event.actionId != AddCharacterAttribute &&
      event.actionId != CancelCreateAttribute)
    return true;
  if (attributesOpen_ && !attributeModalOpen_ &&
      event.actionId != OpenCreateAttribute &&
      event.actionId != CloseCampaignAttributes &&
      event.actionId != SelectCampaignAttribute &&
      event.actionId != DeleteCharacterAttribute)
    return true;
  if (viewerViews_.pdfPageModalOpen || event.actionId == OpenPdfPageDialog) {
    viewer_.action(event);
    attributeWindows();
    return true;
  }
  if (event.actionId == CloseCharacterBuilder && activate) {
    close();
    return true;
  }
  if (event.type == UIEventType::ValueChanged) {
    if (event.actionId == ChooseCharacterPdf) {
      const auto n = ui_.combo(pdfChoice_)->selected;
      if (n < pdfPaths_.size()) {
        draft_.pdf = pdfPaths_[n];
        // Reposition the existing fields on page one for the new document;
        // keep IDs and links so saved player values remain associated.
        for (size_t i = 0; i < draft_.fields.size(); ++i) {
          auto &f = draft_.fields[i];
          f.page = 1;
          f.x = std::min(.02, 1. - f.width);
          f.y = std::min(.04 + .12 * (i % 8), 1. - f.height);
        }
        selected_ = 0;
        refreshChoices();
        loadPdf();
        message("PDF changed; place fields for this document.");
      }
    } else if (event.actionId == SelectCharacterField) {
      const auto n = ui_.combo(fieldChoice_)->selected;
      if (n < fieldIds_.size())
        selectField(fieldIds_[n]);
    } else if (event.actionId == SelectCharacterAttribute) {
      const auto n = ui_.combo(linkChoice_)->selected;
      if (n < attributeIds_.size()) {
        if (const auto *f = field(selected_))
          ui_.setInputText(fieldDefault_, f->defaultValue);
        for (const auto &a : draft_.attributes)
          if (a.id == attributeIds_[n]) {
            ui_.setInputText(fieldDefault_, a.defaultValue);
          }
      }
    }
    return true;
  }
  if (!activate)
    return true;
  switch (event.actionId) {
  case SaveCharacterTemplate:
    save();
    break;
  case AddCharacterText:
  case AddCharacterCheckbox:
    placing_ = true;
    placingKind_ = event.actionId == AddCharacterText
                       ? vtt::CharacterFieldKind::Text
                       : vtt::CharacterFieldKind::Checkbox;
    message("Click and drag on the PDF to place a field. Escape cancels.");
    break;
  case ApplyCharacterField:
    if (auto *f = field(selected_)) {
      const auto n = ui_.combo(linkChoice_)->selected;
      const auto link =
          n < attributeIds_.size() ? attributeIds_[n] : f->attribute;
      if (link != f->attribute && f->attribute &&
          std::count_if(draft_.fields.begin(), draft_.fields.end(),
                        [&](const auto &other) {
                          return other.attribute == f->attribute;
                        }) == 1) {
        message("This attribute needs a field. Link another field first, or "
                "delete the attribute in Campaign Attributes.");
        break;
      }
      const auto required = std::find_if(draft_.attributes.begin(), draft_.attributes.end(),
                                         [&](const auto &a) { return a.id == link; });
      if (required != draft_.attributes.end() &&
          (!vtt::validRequiredValue(required->role, ui_.input(fieldDefault_)->text) ||
           (required->role != vtt::CharacterAttributeRole::Generic && f->kind != vtt::CharacterFieldKind::Text))) {
        message("Name is required (1-48 bytes); Max Health must be a whole number from 1 to 1000000. Both need text fields.");
        break;
      }
      f->name = ui_.input(fieldName_)->text;
      f->defaultValue = ui_.input(fieldDefault_)->text;
      f->attribute = link;
      for (auto &a : draft_.attributes)
        if (a.id == f->attribute) {
          a.defaultValue = f->defaultValue;
        }
      rebuildFields();
      refreshChoices();
    }
    break;
  case DeleteCharacterField:
    if (const auto *f = field(selected_);
        f && f->attribute &&
        std::count_if(draft_.fields.begin(), draft_.fields.end(),
                      [&](const auto &other) {
                        return other.attribute == f->attribute;
                      }) == 1) {
      message("This is the attribute's last field. Delete the attribute in "
              "Campaign Attributes first.");
      break;
    }
    std::erase_if(draft_.fields, [&](auto &f) { return f.id == selected_; });
    selected_ = 0;
    rebuildFields();
    refreshChoices();
    break;
  case OpenCampaignAttributes:
    placing_ = drawing_ = false;
    dragField_ = 0;
    SDL_CaptureMouse(false);
    if (ui_.container(ghost_))
      ui_.setVisible(ui_.container(ghost_)->placement, false);
    attributesOpen_ = true;
    refreshAttributes();
    attributeWindows();
    break;
  case CloseCampaignAttributes:
    attributesOpen_ = false;
    attributeWindows();
    break;
  case OpenCreateAttribute:
    openAttributeModal();
    break;
  case CancelCreateAttribute:
    attributeModalOpen_ = false;
    attributeWindows();
    break;
  case AddCharacterAttribute: {
    if (!attributeModalOpen_)
      break;
    const auto name = ui_.input(attributeName_)->text,
               value = ui_.input(attributeDefault_)->text;
    auto error = [&](const char *text) {
      ui_.setLabelText(attributeError_, text);
    };
    if (!net::validField(name, 64, net::TextEncoding::Utf8) ||
        name.find_first_not_of(' ') == std::string::npos ||
        (!value.empty() &&
         !net::validField(value, 256, net::TextEncoding::Utf8))) {
      error("Enter a name (1-64 bytes) and a default value\nup to 256 bytes.");
      break;
    }
    auto folded = [](std::string text) {
      for (auto &c : text)
        if (c >= 'A' && c <= 'Z')
          c += 'a' - 'A';
      return text;
    };
    if (std::any_of(
            draft_.attributes.begin(), draft_.attributes.end(),
            [&](const auto &a) { return folded(a.name) == folded(name); })) {
      error("An attribute with that name already exists.");
      break;
    }
    if (draft_.attributes.size() >= 64 || draft_.fields.size() >= 128) {
      error("Maximum 64 attributes and 128 fields per campaign.");
      break;
    }
    auto candidate = draft_;
    auto id = nextId(candidate.attributes);
    uint32_t fieldId = nextId(candidate.fields);
    if (const auto *saved = vtt::findSheet(session_.characters(), draft_.id)) {
      id = id && nextId(saved->attributes)
               ? std::max(id, nextId(saved->attributes))
               : 0;
      fieldId = fieldId && nextId(saved->fields)
                    ? std::max(fieldId, nextId(saved->fields))
                    : 0;
    }
    if (!id || !fieldId) {
      error("No attribute or field IDs available.");
      break;
    }
    candidate.attributes.push_back({id, name, value});
    candidate.fields.push_back(
        {fieldId, 1, id, name, vtt::CharacterFieldKind::Text, .02,
         .04 + .12 * (candidate.fields.size() % 8), .3, .045, value});
    draft_ = std::move(candidate);
    selectedAttribute_ = id;
    attributeModalOpen_ = false;
    selectField(fieldId);
    rebuildFields();
    refreshAttributes();
    attributeWindows();
    message("Attribute created with a linked field on page 1. Close Attributes "
            "to position it.");
    break;
  }
  case SelectCampaignAttribute:
    for (const auto &[id, button] : attributeButtons_)
      if (event.source == componentRef(ComponentType::Button, button)) {
        selectedAttribute_ = id;
        const auto f =
            std::find_if(draft_.fields.begin(), draft_.fields.end(),
                         [&](const auto &f) { return f.attribute == id; });
        if (f != draft_.fields.end())
          selectField(f->id);
        refreshAttributes();
        break;
      }
    break;
  case DeleteCharacterAttribute:
    if (attributesOpen_ && selectedAttribute_) {
      const auto id = selectedAttribute_;
      if (std::any_of(draft_.attributes.begin(), draft_.attributes.end(), [&](const auto &a) {
            return a.id == id && a.role != vtt::CharacterAttributeRole::Generic;
          })) {
        message("Name and Max Health are mandatory and cannot be deleted.");
        break;
      }
      std::erase_if(draft_.attributes, [&](auto &a) { return a.id == id; });
      for (auto &f : draft_.fields)
        if (f.attribute == id)
          f.attribute = 0;
      selectedAttribute_ = 0;
      refreshChoices();
      refreshAttributes();
      rebuildFields();
    }
    break;
  default:
    viewer_.action(event);
    break;
  }
  return true;
}
bool CharacterSheetBuilder::escape() {
  if (!active())
    return false;
  if (attributeModalOpen_) {
    attributeModalOpen_ = false;
    attributeWindows();
    return true;
  }
  if (attributesOpen_) {
    attributesOpen_ = false;
    attributeWindows();
    return true;
  }
  if (viewerViews_.pdfPageModalOpen) {
    viewer_.closePageDialog();
    attributeWindows();
    return true;
  }
  if (placing_ || drawing_) {
    placing_ = drawing_ = false;
    SDL_CaptureMouse(false);
    if (ui_.container(ghost_))
      ui_.setVisible(ui_.container(ghost_)->placement, false);
    message("Field placement cancelled.");
    return true;
  }
  close();
  return true;
}
void CharacterSheetBuilder::pointer(const SDL_Event &event, bool) {
  if (!active() || viewerViews_.pdfPageModalOpen || attributesOpen_)
    return;
  if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
    drawing_ = false;
    dragField_ = 0;
    SDL_CaptureMouse(false);
    if (ui_.container(ghost_))
      ui_.setVisible(ui_.container(ghost_)->placement, false);
  }
  if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
      event.button.button == SDL_BUTTON_LEFT && viewer_.pageReady()) {
    const auto paper = ui_.container(viewer_.tabletopElement())->outer;
    const auto hit = ui_.hitTest(event.button.x, event.button.y);
    if (placing_ && inside(paper, event.button.x, event.button.y) &&
        hit == ui_.container(viewer_.tabletopElement())->placement) {
      start_ = {(event.button.x - paper.x) / paper.w,
                (event.button.y - paper.y) / paper.h};
      drawing_ = true;
      SDL_CaptureMouse(true);
      return;
    }
    for (auto it = fieldUi_.rbegin(); it != fieldUi_.rend(); ++it) {
      const auto &row = *it;
      const auto rect = ui_.container(row.box)->outer;
      const bool grip =
          ui_.resizeCursorAt(event.button.x, event.button.y).has_value() &&
          inside({rect.x - 6, rect.y - 6, rect.w + 12, rect.h + 12},
                 event.button.x, event.button.y);
      if (hit == ui_.container(row.box)->placement || grip) {
        selectField(row.id);
        dragField_ = row.id;
        return;
      }
    }
  }
  if (dragField_) {
    if (event.type == SDL_EVENT_MOUSE_MOTION ||
        event.type == SDL_EVENT_MOUSE_BUTTON_UP)
      captureField(dragField_);
    if (event.type == SDL_EVENT_MOUSE_BUTTON_UP)
      dragField_ = 0;
    layoutFields();
    return;
  }
  if (drawing_ && (event.type == SDL_EVENT_MOUSE_MOTION ||
                   event.type == SDL_EVENT_MOUSE_BUTTON_UP)) {
    const auto paper = ui_.container(viewer_.tabletopElement())->outer;
    const float mx =
        event.type == SDL_EVENT_MOUSE_MOTION ? event.motion.x : event.button.x;
    const float my =
        event.type == SDL_EVENT_MOUSE_MOTION ? event.motion.y : event.button.y;
    const float x = std::clamp((mx - paper.x) / paper.w, 0.f, 1.f),
                y = std::clamp((my - paper.y) / paper.h, 0.f, 1.f);
    const double left = std::min(start_.x, x), top = std::min(start_.y, y),
                 w = std::abs(x - start_.x), h = std::abs(y - start_.y);
    if (ui_.container(ghost_)) {
      ui_.setPlacement(ui_.container(ghost_)->placement,
                       {float(left * paper.w), float(top * paper.h),
                        float(w * paper.w), float(h * paper.h)});
      ui_.setContainerSize(ghost_, float(w * paper.w), float(h * paper.h));
    }
    if (event.type == SDL_EVENT_MOUSE_BUTTON_UP) {
      drawing_ = placing_ = false;
      SDL_CaptureMouse(false);
      if (ui_.container(ghost_))
        ui_.setVisible(ui_.container(ghost_)->placement, false);
      if (w * paper.w >= 8 && h * paper.h >= 8 && draft_.fields.size() < 128) {
        auto id = nextId(draft_.fields);
        if (const auto *saved =
                vtt::findSheet(session_.characters(), draft_.id))
          id = id && nextId(saved->fields) ? std::max(id, nextId(saved->fields))
                                           : 0;
        if (!id) {
          message("No field IDs available.");
          return;
        }
        draft_.fields.push_back({id, viewer_.page(), 0,
                                 "Field " + std::to_string(id), placingKind_,
                                 left, top, w, h});
        selectField(id);
        rebuildFields();
        message("Field placed. Drag it or resize its edges; save when ready.");
      } else
        message("Draw a field at least 8 pixels wide and tall (maximum 128 "
                "fields).");
    }
    return;
  }
  viewer_.pointer(event);
  if (viewer_.pageReady() && shownPage_ != viewer_.page())
    rebuildFields();
  layoutFields();
}
void CharacterSheetBuilder::poll() {
  if (!built_)
    return;
  if (!session_.inCampaign() || !session_.campaign() ||
      (!campaign_.empty() && campaign_ != session_.campaign()->directory)) {
    if (active()) {
      reset();
      ui_.changeView(views_.game);
    }
    return;
  }
  if (!active())
    return;
  viewer_.poll();
  if (viewer_.pageReady() && shownPage_ != viewer_.page())
    rebuildFields();
  if (dataRevision_ != session_.characterRevision()) {
    dataRevision_ = session_.characterRevision();
    refreshChoices();
  }
  layoutFields();
  ui_.update();
}
} // namespace app_ui
