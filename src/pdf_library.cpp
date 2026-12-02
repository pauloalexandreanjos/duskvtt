#include "pdf_library.hpp"
#include <algorithm>
#include <atomic>
#include <charconv>

namespace app_ui {
using namespace dusk;
using namespace dusk::ui;
namespace {
std::string utf8(const std::filesystem::path &path) {
  const auto text = path.u8string();
  return {text.begin(), text.end()};
}
std::string filename(std::string_view relative) {
  return utf8(
      std::filesystem::path(std::u8string(relative.begin(), relative.end()))
          .filename());
}
bool contains(Rect rect, float x, float y) {
  return x >= rect.x && y >= rect.y && x < rect.x + rect.w &&
         y < rect.y + rect.h;
}
float textWidth(Renderer &renderer, std::string_view text) {
  const auto measured = renderer.measureTextGlyphs(text).w;
  return measured > 0 ? measured
                      : 8.f * std::count_if(text.begin(), text.end(),
                                            [](unsigned char c) {
                                              return (c & 0xc0) != 0x80;
                                            });
}
std::string wrapFilename(Renderer &renderer, std::string_view text,
                         float width) {
  std::string result, line;
  for (size_t i = 0; i < text.size();) {
    size_t end = i + 1;
    while (end < text.size() &&
           (static_cast<unsigned char>(text[end]) & 0xc0) == 0x80)
      ++end;
    const size_t previous = line.size();
    line.append(text.substr(i, end - i));
    i = end;
    if (previous && textWidth(renderer, line) > width) {
      const auto separator = line.find_last_of(" _-", previous - 1);
      const size_t split = separator != std::string::npos && separator > 0
                               ? separator + 1
                               : previous;
      auto finished = line.substr(0, split);
      while (!finished.empty() && finished.back() == ' ')
        finished.pop_back();
      result += finished + '\n';
      line.erase(0, split);
    }
  }
  return result + line;
}
} // namespace
bool PdfLibrary::build(const JsonDocument &theme, bool viewerOnly) {
  viewerOnly_ = viewerOnly;
  if (viewerOnly_) {
    static std::atomic_uint64_t nextViewer{0};
    texturePrefix_ = "pdf-viewer-" + std::to_string(++nextViewer) + "-page-";
  }
  bool ok = true;
  rowStyle_ = theme.styles.at("button").at("default");
  auto label = [&](ContainerId parent, std::string text, Placement p,
                   bool title = false) {
    auto id = ui_.createLabel(std::move(text));
    ok &= ui_.setLabelStyle(
        id, theme.styles.at("label").at(title ? "title" : "default"));
    ok &= bool(ui_.addLabel(parent, id, Layer::Outer, p));
    return id;
  };
  auto button = [&](ContainerId parent, std::string text, uint32_t action,
                    Placement p) {
    auto id = ui_.createButton(std::move(text), action);
    ok &= ui_.setButtonStyle(id, rowStyle_);
    ok &= bool(ui_.addButton(parent, id, Layer::Outer, p));
    return id;
  };
  if (!viewerOnly_) {
    library_ = views_.library;
    ok &= ui_.setMargins(library_, {84, 14, 14, 14});
    ok &= ui_.setScrollable(library_, false);
    add_ = button(library_, "", AddPdf, {14, 44, 32, 32, Alignment::End});
    auto addStyle = *ui_.style(theme.styles.at("button").at("none"));
    // Sprite skins use the existing HSV state filters without a button
    // backdrop.
    addStyle.backgroundType = BackgroundType::Texture;
    addStyle.resource = theme.resources.at("new");
    addStyle.hoverHSV = HSVFilter{15, 1, 1};
    ok &= ui_.setButtonStyle(add_, ui_.createStyle(addStyle));
    ui_.addHint(add_, "Add PDF");
    libraryStatus_ = label(library_, "", {14, 44,
        std::max(1.f, ui_.container(library_)->width - 74), 32});
    empty_ = label(library_, "No PDFs yet.", {14, 96, 232, 32});
    const float listWidth = ui_.container(library_)->width - 28;
    const float listHeight = ui_.container(library_)->height - 98;
    list_ = ui_.createContainer(listWidth, listHeight);
    ok &= bool(ui_.addInnerContainer(library_, list_, {0, 0, listWidth, listHeight}));
    ok &= ui_.setFollowParentResize(list_, true);
    ok &= ui_.setScrollable(list_, true);
    ok &= ui_.setHitBackground(list_, true);
    ok &=
        ui_.setScrollbarStyles(list_, theme.styles.at("scrollbar").at("track"),
                               theme.styles.at("scrollbar").at("thumb"));
    fileIcon_ = theme.resources.at("pdf-icon");
    labelStyle_ = theme.styles.at("label").at("default");
    Style fileStyle;
    fileStyle.backgroundType = BackgroundType::SolidColor;
    fileStyle.normal = Color(0, 0, 0, 0);
    fileStyle.hover = Color(1, 1, 1, .12f);
    fileStyle.pressed = Color(1, .75f, .25f, .24f);
    fileStyle.focused = Color(1, .75f, .25f, .12f);
    fileStyle_ = ui_.createStyle(fileStyle);
    fileStyle.normal = Color(1, .75f, .25f, .20f);
    selectedFileStyle_ = ui_.createStyle(fileStyle);
    dragPreview_ = ui_.createContainer(48, 48);
    ok &= bool(ui_.addOuterContainer(
        views_.gameWorkspace, dragPreview_,
        {0, 0, 48, 48, Alignment::Start, Alignment::Start, false}));
    const auto preview = ui_.createImage(fileIcon_);
    ok &=
        bool(ui_.addImage(dragPreview_, preview, Layer::Inner, {0, 0, 48, 48}));
  }
  // Only the paper takes mouse input; the tabletop around it stays available.
  element_ = ui_.createContainer(450, 600);
  ok &= bool(ui_.addInnerContainer(
      views_.tabletopElements, element_,
      {0, 0, 450, 600, Alignment::Start, Alignment::Start, false}));
  ok &= ui_.setHitBackground(element_, true);
  pageResource_ = ui_.createResource(INVALID_TEXTURE_ID, {0, 0, 1, 1});
  pageImage_ = ui_.createImage(pageResource_);
  ok &= ui_.setImageSampler(pageImage_, SamplerMode::Linear);
  ok &= bool(ui_.addImage(
      element_, pageImage_, Layer::Inner,
      {0, 0, 450, 600, Alignment::Start, Alignment::Start, false}));
  auto floatingStyle = *ui_.style(theme.styles.at("label").at("default"));
  floatingStyle.backgroundType = BackgroundType::SolidColor;
  floatingStyle.backgroundColor = Color(0, 0, 0, .7f);
  floatingStyle.text = Color::white();
  const auto style = ui_.createStyle(floatingStyle);
  pageLabel_ = label(element_, "", {0, -34, 120, 28, Alignment::Center});
  pageButton_ = button(element_, "", OpenPdfPageDialog,
                       {0, -34, 120, 28, Alignment::Center});
  ok &= ui_.setButtonStyle(pageButton_, theme.styles.at("button").at("none"));
  ui_.addHint(pageButton_, "Go to page");
  close_ = button(element_, "", ClosePdf, {289, -34, 28, 28});
  ok &= ui_.setButtonStyle(close_, theme.styles.at("button").at("none"));
  ok &= ui_.setButtonIcon(close_, theme.resources.at("close"));
  ui_.addHint(close_, "Close PDF");
  if (viewerOnly_)
    ui_.setVisible(ui_.button(close_)->placement, false);
  statusBox_ = ui_.createContainer(220, 52);
  ok &= bool(ui_.addOuterContainer(
      element_, statusBox_,
      {0, 0, 220, 52, Alignment::Center, Alignment::Center, false}));
  ok &= ui_.setContainerStyle(statusBox_, style);
  viewerStatus_ = label(statusBox_, "",
                        {0, 0, 196, 28, Alignment::Center, Alignment::Center});
  ui_.setLabelStyle(pageLabel_, style);
  ui_.setLabelStyle(viewerStatus_, style);
  ui_.addHint(element_, "Drag to move. Wheel to zoom. Click the left or right "
                        "edge to turn pages. Escape closes the PDF.");
  // Inner siblings draw above the workspace, below the exit overlay (Outer).
  const auto workspace = ui_.container(views_.gameWorkspace);
  const float width = workspace->width, height = workspace->height;
  views_.pdfPageModal = ui_.createContainer(width, height);
  ok &= bool(ui_.addInnerContainer(
      ui_.rootContainer(views_.game), views_.pdfPageModal,
      {0, 0, width, height, Alignment::Start, Alignment::Start, false}));
  Style backdrop;
  backdrop.backgroundType = BackgroundType::SolidColor;
  backdrop.backgroundColor = Color(0, 0, 0, .5f);
  ok &= ui_.setContainerStyle(views_.pdfPageModal, ui_.createStyle(backdrop));
  ok &= ui_.setHitBackground(views_.pdfPageModal, true);
  const auto dialog = ui_.createContainer(480, 260);
  ok &= bool(ui_.addInnerContainer(
      views_.pdfPageModal, dialog,
      {0, 0, 480, 260, Alignment::Center, Alignment::Center}));
  ok &= ui_.setContainerStyle(dialog,
                              theme.styles.at("window").at("default-window"));
  ok &= ui_.setHitBackground(dialog, true);
  ok &= bool(createWindowHeader(ui_, theme, dialog, "Go to page"));
  label(dialog, "Page number", {24, 50, 432, 28});
  pageInput_ = ui_.createInput("Page number", ConfirmPdfPage);
  ok &= ui_.setInputStyle(pageInput_, theme.styles.at("input").at("default"));
  ok &= bool(ui_.addInput(dialog, pageInput_, Layer::Outer, {24, 82, 432, 42}));
  pageError_ = label(dialog, "", {24, 130, 432, 48});
  ok &= ui_.setLabelStyle(pageError_, theme.styles.at("label").at("error"));
  button(dialog, "Cancel", CancelPdfPage, {24, 194, 204, 42});
  button(dialog, "Confirm", ConfirmPdfPage, {252, 194, 204, 42});
  built_ = ok;
  if (ok)
    updateControls();
  return ok;
}
bool PdfLibrary::visible(ContainerId window) const {
  const auto *container = ui_.container(window);
  return container && ui_.element(container->placement)->placement.visible;
}
void PdfLibrary::cancelWork() {
  if (worker_.joinable()) {
    worker_.request_stop();
    worker_.join();
  }
  work_.reset();
}
void PdfLibrary::cancelPrefetch() {
  if (prefetchWorker_.joinable()) {
    prefetchWorker_.request_stop();
    prefetchWorker_.join();
  }
  prefetchWork_.reset();
  prefetchPage_ = 0;
}
bool PdfLibrary::inCacheWindow(unsigned page) const {
  return page >= 1 && page <= pages_ &&
         (page > page_ ? page - page_ : page_ - page) <= CacheRadius;
}
void PdfLibrary::trimCache() {
  if (prefetchWork_ && !inCacheWindow(prefetchPage_))
    cancelPrefetch();
  for (auto it = pageCache_.begin(); it != pageCache_.end();) {
    if (inCacheWindow(it->first)) {
      ++it;
    } else {
      for (const auto &image : {it->second.preview, it->second.detail})
        if (image)
          gpu_.renderer().textures().release(image->texture);
      it = pageCache_.erase(it);
    }
  }
  std::erase_if(failedPrefetch_,
                [&](const auto &key) { return !inCacheWindow(key.first); });
}
bool PdfLibrary::hasCachedPage(unsigned page, unsigned dimension) const {
  const auto found = pageCache_.find(page);
  return found != pageCache_.end() &&
         (dimension == DetailDimension ? found->second.detail.has_value()
                                       : found->second.preview.has_value());
}
bool PdfLibrary::cachePage(const Result &result) {
  if (hasCachedPage(result.page, result.maxDimension))
    return true;
  if (!result.raster || !*result.raster)
    return false;
  auto &textures = gpu_.renderer().textures();
  const auto name = texturePrefix_ + std::to_string(result.page) +
                    (result.maxDimension == DetailDimension ? "-detail" : "");
  textures.load(name, utf8(result.raster->image));
  const auto texture = textures.findId(name);
  const bool uploaded = textures.execute();
  if (!texture || !uploaded) {
    if (texture)
      textures.release(*texture);
    return false;
  }
  const auto &image = textures.access(*texture);
  const CachedImage cached{*texture,
                           {float(image.getWidth()), float(image.getHeight())}};
  auto &page = pageCache_[result.page];
  // Raster rounding can differ between resolutions. Keep one geometry per page
  // so an asynchronous texture replacement never moves or resizes the paper.
  if (!page.preview && !page.detail)
    page.size = cached.size;
  (result.maxDimension == DetailDimension ? page.detail : page.preview) =
      cached;
  return true;
}
void PdfLibrary::updateResolution() {
  const auto found = pageCache_.find(page_);
  if (found == pageCache_.end())
    return;
  const auto workspace = ui_.container(views_.gameWorkspace)->content;
  const auto paper = ui_.element(ui_.container(element_)->placement)->placement;
  auto *window = gpu_.getDevice().getWindow(gpu_.windowId()).pointer();
  const float density = SDL_GetWindowPixelDensity(window);
  detailWanted_ =
      paper.width > workspace.w || paper.height > workspace.h ||
      std::max(paper.width, paper.height) * density > PreviewDimension;
  const auto &cached = found->second;
  const auto &preferred = detailWanted_ ? cached.detail : cached.preview;
  const auto &fallback = detailWanted_ ? cached.preview : cached.detail;
  const auto &image = preferred ? preferred : fallback;
  if (image && pageTexture_ != image->texture) {
    pageTexture_ = image->texture;
    ui_.setResource(pageResource_, pageTexture_,
                    {0, 0, image->size.x, image->size.y});
    ui_.setVisible(ui_.image(pageImage_)->placement, true);
  }
  const bool needsDetail = detailWanted_ && !cached.detail &&
                           !failedPrefetch_.contains({page_, DetailDimension});
  if (prefetchWork_ &&
      ((needsDetail &&
        (prefetchPage_ != page_ || prefetchDimension_ != DetailDimension)) ||
       (!detailWanted_ && prefetchDimension_ == DetailDimension)))
    cancelPrefetch();
}
void PdfLibrary::displayPage(unsigned page) {
  const auto &cached = pageCache_.at(page);
  pageSize_ = cached.size;
  page_ = page;
  ui_.setLabelText(viewerStatus_, "");
  trimCache();
  updateControls();
  layoutPage();
}
void PdfLibrary::prefetch() {
  if (prefetchWork_) {
    std::optional<Result> completed;
    {
      std::lock_guard lock(prefetchWork_->mutex);
      completed = std::move(prefetchWork_->result);
    }
    if (!completed)
      return;
    if (prefetchWorker_.joinable())
      prefetchWorker_.join();
    prefetchWork_.reset();
    prefetchPage_ = 0;
    if (completed->relative == document_ && inCacheWindow(completed->page)) {
      if (!cachePage(*completed))
        failedPrefetch_.insert({completed->page, completed->maxDimension});
      else if (completed->page == page_)
        updateResolution();
    }
  }
  if (loading() || document_.empty() || !pages_ || !session_.campaign() ||
      ui_.activeView() != views_.game || views_.exitModalOpen)
    return;
  const auto queue = [&](unsigned page, unsigned dimension) {
    if (!inCacheWindow(page) || hasCachedPage(page, dimension) ||
        failedPrefetch_.contains({page, dimension}))
      return false;
    std::string error;
    const auto source = vtt::checkedAssetPath(
        session_.campaign()->directory / "assets", document_, false, error);
    if (!source)
      return false;
    prefetchPage_ = page;
    prefetchDimension_ = dimension;
    prefetchWork_ = std::make_shared<Work>();
    const auto state = prefetchWork_;
    Result request{false, *source, document_, page, {pages_, {}}};
    request.maxDimension = dimension;
    prefetchWorker_ = std::jthread(
        [state, request = std::move(request)](std::stop_token stop) mutable {
          request.raster = vtt::renderPdfPage(request.source, request.page,
                                              request.maxDimension, stop);
          std::lock_guard lock(state->mutex);
          state->result = std::move(request);
        });
    return true;
  };
  // Sharpen the visible page first, then fill nearby previews. Detailed nearby
  // pages follow while zoomed in. Neither pass blocks input or sets loading().
  if (detailWanted_ && queue(page_, DetailDimension))
    return;
  for (const auto dimension : {PreviewDimension, DetailDimension}) {
    if (dimension == DetailDimension && !detailWanted_)
      break;
    for (unsigned distance = 1; distance <= CacheRadius; ++distance) {
      for (const auto page :
           {page_ + distance, page_ > distance ? page_ - distance : 0})
        if (queue(page, dimension))
          return;
    }
  }
}
void PdfLibrary::releasePage() {
  ui_.setVisible(ui_.image(pageImage_) ? ui_.image(pageImage_)->placement
                                       : ElementId{},
                 false);
  for (const auto &[page, cached] : pageCache_)
    for (const auto &image : {cached.preview, cached.detail})
      if (image)
        gpu_.renderer().textures().release(image->texture);
  pageCache_.clear();
  failedPrefetch_.clear();
  pageTexture_ = INVALID_TEXTURE_ID;
  detailWanted_ = false;
}
void PdfLibrary::closePdf() {
  closePageDialog();
  cancelWork();
  cancelPrefetch();
  releasePage();
  if (built_)
    ui_.setVisible(ui_.container(element_)->placement, false);
  dragging_ = false;
  SDL_CaptureMouse(false);
  document_.clear();
  pages_ = 0;
}
void PdfLibrary::reset() {
  cancelFileDrag();
  picker_.cancel();
  closePdf();
  if (built_) {
    if (!viewerOnly_)
      showSideWindow(ui_, views_, SideWindow::Library, false, true);
    for (auto group : groups_)
      ui_.destroyContainer(group);
    if (!viewerOnly_) ui_.setLabelText(libraryStatus_, "");
  }
  groups_.clear();
  rows_.clear();
  files_.clear();
  selected_.clear();
  campaignDirectory_.clear();
}
void PdfLibrary::updateControls() {
  if (!built_)
    return;
  const bool dm = session_.mode() == vtt::Mode::DM;
  if (!viewerOnly_) {
    const auto addPlacement = ui_.button(add_)->placement;
    if (ui_.element(addPlacement)->placement.visible != dm)
      ui_.setVisible(addPlacement, dm);
    const auto statusPlacement = ui_.label(libraryStatus_)->placement;
    auto status = ui_.element(statusPlacement)->placement;
    const float width = std::max(1.f, ui_.container(library_)->width - (dm ? 74 : 28));
    if (status.width != width) {
      status.width = width;
      ui_.setPlacement(statusPlacement, status);
    }
  }
  const auto enable = [&](ButtonId button, bool enabled) {
    if (ui_.button(button)->enabled != enabled)
      ui_.setButtonEnabled(button, enabled);
  };
  if (!viewerOnly_)
    enable(add_, dm && !loading() && !picker_.pending());
  for (const auto &file : rows_) {
    enable(file.button, !loading() && !session_.syncingAssets());
    const auto style =
        selected_ == file.asset.path ? selectedFileStyle_ : fileStyle_;
    if (ui_.button(file.button)->style != style)
      ui_.setButtonStyle(file.button, style);
  }
  const auto pageText =
      pages_ ? std::to_string(page_) + " / " + std::to_string(pages_) : "";
  if (ui_.label(pageLabel_)->text != pageText) {
    ui_.setLabelText(pageLabel_, pageText);
    const float measured = gpu_.renderer().measureTextGlyphs(pageText).w;
    auto p = ui_.element(ui_.label(pageLabel_)->placement)->placement;
    p.width = (measured > 0 ? std::ceil(measured) : pageText.size() * 8.f) + 10;
    ui_.setPlacement(ui_.label(pageLabel_)->placement, p);
    ui_.setPlacement(ui_.button(pageButton_)->placement, p);
  }
  const auto counter = ui_.label(pageLabel_)->placement;
  if (ui_.element(counter)->placement.visible != (pages_ != 0))
    ui_.setVisible(counter, pages_ != 0);
  const auto pageButton = ui_.button(pageButton_)->placement;
  if (ui_.element(pageButton)->placement.visible != (pages_ != 0))
    ui_.setVisible(pageButton, pages_ != 0);
  enable(pageButton_, pages_ != 0 && !loading());
  const auto status = ui_.container(statusBox_)->placement;
  const auto &text = ui_.label(viewerStatus_)->text;
  const bool showStatus = !text.empty();
  if (showStatus) {
    const float measured = gpu_.renderer().measureTextGlyphs(text).w;
    const float textWidth =
        measured > 0 ? std::ceil(measured) : text.size() * 8.f;
    const float boxWidth = std::clamp(textWidth + 42, 140.f, 500.f);
    if (ui_.container(statusBox_)->width != boxWidth)
      ui_.setContainerSize(statusBox_, boxWidth, 52);
    const auto label = ui_.label(viewerStatus_)->placement;
    auto p = ui_.element(label)->placement;
    const float width = std::min(textWidth + 10, boxWidth - 24);
    if (p.width != width) {
      p.width = width;
      ui_.setPlacement(label, p);
    }
  }
  if (ui_.element(status)->placement.visible != showStatus)
    ui_.setVisible(status, showStatus);
}
void PdfLibrary::refreshList() {
  if (!built_ || !session_.campaign() || session_.syncingAssets()) {
    if (built_ && !viewerOnly_ && session_.syncingAssets())
      ui_.setLabelText(libraryStatus_, "Syncing documents...");
    updateControls();
    return;
  }
  const auto files = vtt::libraryPdfs(session_.assetFiles());
  if (viewerOnly_) {
    if (files != files_) {
      const auto old =
          std::find_if(files_.begin(), files_.end(),
                       [&](const auto &f) { return f.path == document_; });
      const auto current =
          std::find_if(files.begin(), files.end(),
                       [&](const auto &f) { return f.path == document_; });
      const bool reload = old != files_.end() && current != files.end() &&
                          old->digest != current->digest;
      if (!document_.empty() && current == files.end())
        closePdf();
      files_ = files;
      if (reload)
        openDocument(document_);
    }
    updateControls();
    return;
  }
  if (ui_.label(libraryStatus_)->text == "Syncing documents...")
    ui_.setLabelText(libraryStatus_, "Drag a file to the table.");
  if (files != files_) {
    cancelFileDrag();
    const auto old =
        std::find_if(files_.begin(), files_.end(),
                     [&](const auto &f) { return f.path == document_; });
    const auto current =
        std::find_if(files.begin(), files.end(),
                     [&](const auto &f) { return f.path == document_; });
    const bool reload = old != files_.end() && current != files.end() &&
                        old->digest != current->digest;
    if (!document_.empty() && current == files.end())
      closePdf();
    for (auto group : groups_)
      ui_.destroyContainer(group);
    groups_.clear();
    rows_.clear();
    files_ = files;
    for (size_t i = 0; i < files_.size(); ++i) {
      if (i % INNER_BUFFER_SIZE == 0) {
        const auto group = ui_.createContainer(232, 1);
        ui_.addInnerContainer(list_, group, {0, 0, 232, 1});
        groups_.push_back(group);
      }
      const auto cell = ui_.createContainer(100, 100);
      ui_.addInnerContainer(groups_.back(), cell, {0, 0, 100, 100});
      const auto button = ui_.createButton("", SelectLibraryPdf);
      ui_.setButtonStyle(button, fileStyle_);
      ui_.addHint(button,
                  files_[i].path + "\nDrag out to open, or double click");
      ui_.addButton(cell, button, Layer::Inner, {0, 0, 100, 100});
      const auto icon = ui_.createImage(fileIcon_);
      ui_.addImage(cell, icon, Layer::Inner, {26, 8, 48, 48});
      const auto caption = ui_.createLabel("");
      ui_.setLabelStyle(caption, labelStyle_);
      ui_.addLabel(cell, caption, Layer::Inner, {0, 72, 100, 28});
      rows_.push_back({files_[i], cell, button, icon, caption});
    }
    listWidth_ = 0;
    if (std::none_of(files_.begin(), files_.end(),
                     [&](const auto &f) { return f.path == selected_; }))
      selected_.clear();
    if (reload)
      openDocument(document_);
  }
  const auto empty = ui_.label(empty_)->placement;
  if (ui_.element(empty)->placement.visible != files_.empty())
    ui_.setVisible(empty, files_.empty());
  updateControls();
}
void PdfLibrary::layoutFiles() {
  const float width = std::max(80.f, ui_.container(list_)->content.w - 12);
  if (width == listWidth_)
    return;
  listWidth_ = width;
  constexpr float gap = 8;
  const size_t columns = std::max(size_t(1), size_t((width + gap) / 100));
  const float cellWidth = (width - (columns - 1) * gap) / columns;
  auto &renderer = gpu_.renderer();
  const float lineHeight = std::max(16.f, renderer.measureTextGlyphs("M").h);
  float groupY = 0;
  for (size_t groupIndex = 0; groupIndex < groups_.size(); ++groupIndex) {
    const size_t begin = groupIndex * INNER_BUFFER_SIZE;
    const size_t end = std::min(begin + INNER_BUFFER_SIZE, rows_.size());
    float y = 0;
    for (size_t row = begin; row < end; row += columns) {
      const size_t rowEnd = std::min(row + columns, end);
      float height = 100;
      for (size_t i = row; i < rowEnd; ++i) {
        const auto caption = wrapFilename(
            renderer, filename(rows_[i].asset.path), cellWidth - 12);
        const float captionHeight =
            (1 + std::count(caption.begin(), caption.end(), '\n')) * lineHeight;
        height = std::max(height, 72 + captionHeight + 8);
        ui_.setLabelText(rows_[i].caption, caption);
        ui_.setPlacement(
            ui_.label(rows_[i].caption)->placement,
            {0, 72, std::min(cellWidth - 8, textWidth(renderer, caption) + 2),
             captionHeight, Alignment::Center});
      }
      for (size_t i = row; i < rowEnd; ++i) {
        const auto &file = rows_[i];
        ui_.setContainerSize(file.cell, cellWidth, height);
        ui_.setPlacement(ui_.container(file.cell)->placement,
                         {(i - row) * (cellWidth + gap), y, cellWidth, height});
        ui_.setPlacement(ui_.button(file.button)->placement,
                         {0, 0, cellWidth, height});
        ui_.setPlacement(ui_.image(file.icon)->placement,
                         {0, 8, 48, 48, Alignment::Center});
      }
      y += height + gap;
    }
    const auto group = groups_[groupIndex];
    ui_.setContainerSize(group, width, std::max(0.f, y - gap));
    ui_.setPlacement(ui_.container(group)->placement,
                     {0, groupY, width, std::max(0.f, y - gap)});
    groupY += y;
  }
}
void PdfLibrary::cancelFileDrag() {
  if (!draggedFile_.empty())
    SDL_CaptureMouse(false);
  draggedFile_.clear();
  fileDragMoved_ = false;
  if (const auto *preview = ui_.container(dragPreview_);
      preview && ui_.element(preview->placement)->placement.visible)
    ui_.setVisible(preview->placement, false);
}
void PdfLibrary::showLibrary(bool show) {
  if (!show)
    cancelFileDrag();
  if (!viewerOnly_) showGamePanel(ui_, views_, GamePanel::Library, show);
}
void PdfLibrary::open() {
  if (!built_ || !session_.inCampaign() || !session_.campaign())
    return;
  if (campaignDirectory_ != session_.campaign()->directory) {
    reset();
    campaignDirectory_ = session_.campaign()->directory;
  }
  if (session_.mode() == vtt::Mode::DM)
    session_.refreshAssets();
  if (dragging_) {
    dragging_ = false;
    SDL_CaptureMouse(false);
  }
  showLibrary(true);
  ui_.setLabelText(libraryStatus_, "Drag a file to the table.");
  refreshList();
}
void PdfLibrary::start(Result request) {
  // A requested page/import takes priority over speculative rendering.
  cancelPrefetch();
  cancelWork();
  work_ = std::make_shared<Work>();
  const auto state = work_;
  worker_ = std::jthread([state, request = std::move(request)](
                             std::stop_token stop) mutable {
    if (!request.info)
      request.info = vtt::inspectPdf(request.source, stop);
    if (request.info && request.page <= request.info.pages)
      request.raster = vtt::renderPdfPage(request.source, request.page,
                                          request.importing ? 512 : request.maxDimension, stop);
    else if (request.info)
      request.info.error = "The PDF page no longer exists.";
    std::lock_guard lock(state->mutex);
    state->result = std::move(request);
  });
  updateControls();
}
void PdfLibrary::openDocument(std::string_view relative) {
  const std::string path(relative);
  if (!session_.campaign() || !session_.inCampaign() ||
      session_.syncingAssets())
    return;
  if (std::none_of(files_.begin(), files_.end(),
                   [&](const auto &f) { return f.path == path; }))
    return;
  std::string error;
  auto source = vtt::checkedAssetPath(session_.campaign()->directory / "assets",
                                      path, false, error);
  if (!source) {
    ui_.setLabelText(libraryStatus_, error);
    return;
  }
  closePdf();
  document_ = path;
  page_ = 1;
  zoom_ = 1;
  pageSize_ = {450, 600};
  const auto workspace = ui_.container(views_.gameWorkspace)->content;
  viewportWidth_ = workspace.w;
  viewportHeight_ = workspace.h;
  center_ = {workspace.w / 2, workspace.h / 2};
  ui_.setLabelText(viewerStatus_, "Loading PDF...");
  ui_.setVisible(ui_.container(element_)->placement, true);
  layoutPage();
  start({false, *source, path, 1});
}
void PdfLibrary::addFile(const std::filesystem::path &source) {
  if (!session_.campaign() || session_.mode() != vtt::Mode::DM || loading())
    return;
  if (campaignDirectory_ != session_.campaign()->directory) {
    reset();
    campaignDirectory_ = session_.campaign()->directory;
  }
  ui_.setLabelText(libraryStatus_, "Importing PDF...");
  start({true, source, {}, 1});
}
void PdfLibrary::layoutPage() {
  if (!built_ || document_.empty())
    return;
  const auto workspace = ui_.container(views_.gameWorkspace)->content;
  if (workspace.w != viewportWidth_ || workspace.h != viewportHeight_) {
    center_.x += (workspace.w - viewportWidth_) / 2;
    center_.y += (workspace.h - viewportHeight_) / 2;
    viewportWidth_ = workspace.w;
    viewportHeight_ = workspace.h;
  }
  const float scale = .7f *
                      std::min(std::max(1.f, workspace.w) / pageSize_.x,
                               std::max(1.f, workspace.h) / pageSize_.y) *
                      zoom_;
  const float width = pageSize_.x * scale, height = pageSize_.y * scale;
  const float counterWidth =
      pages_ ? ui_.element(ui_.label(pageLabel_)->placement)->placement.width
             : 0;
  const auto closePlacement = ui_.button(close_)->placement;
  auto close = ui_.element(closePlacement)->placement;
  const float closeX = (width + counterWidth) / 2 + 4;
  if (close.x != closeX) {
    close.x = closeX;
    ui_.setPlacement(closePlacement, close);
  }
  const auto placement = ui_.container(element_)->placement;
  auto p = ui_.element(placement)->placement;
  const float x = center_.x - width / 2, y = center_.y - height / 2;
  if (p.x != x || p.y != y || p.width != width || p.height != height) {
    ui_.setContainerSize(element_, width, height);
    p.x = x;
    p.y = y;
    p.width = width;
    p.height = height;
    ui_.setPlacement(placement, p);
    auto image = ui_.element(ui_.image(pageImage_)->placement)->placement;
    image.width = width;
    image.height = height;
    ui_.setPlacement(ui_.image(pageImage_)->placement, image);
  }
  updateResolution();
}
void PdfLibrary::turnPage(int direction) {
  if (loading() || document_.empty() || !session_.campaign() ||
      (direction < 0 ? page_ <= 1 : page_ >= pages_))
    return;
  goToPage(direction < 0 ? page_ - 1 : page_ + 1);
}
bool PdfLibrary::goToPage(unsigned page) {
  if (loading() || document_.empty() || !session_.campaign() || page < 1 ||
      page > pages_)
    return false;
  if (page == page_)
    return true;
  if (pageCache_.contains(page)) {
    displayPage(page);
    return true;
  }
  std::string error;
  const auto source = vtt::checkedAssetPath(
      session_.campaign()->directory / "assets", document_, false, error);
  if (source) {
    ui_.setLabelText(viewerStatus_, "Loading page...");
    start({false, *source, document_, page, {pages_, {}}});
    return true;
  } else {
    ui_.setLabelText(views_.pdfPageModalOpen ? pageError_ : viewerStatus_, error);
    updateControls();
    return false;
  }
}
void PdfLibrary::openPageDialog() {
  if (loading() || !pages_ || !visible(element_))
    return;
  cancelFileDrag();
  dragging_ = false;
  SDL_CaptureMouse(false);
  views_.diceRightPressed = {};
  ui_.setInputText(pageInput_, std::to_string(page_));
  ui_.setLabelText(pageError_, "");
  views_.pdfPageModalOpen = true;
  ui_.setEnabled(ui_.container(views_.gameWorkspace)->placement, false);
  ui_.setVisible(ui_.container(views_.pdfPageModal)->placement, true);
  ui_.update();
}
void PdfLibrary::closePageDialog() {
  if (!views_.pdfPageModalOpen)
    return;
  views_.pdfPageModalOpen = false;
  ui_.setVisible(ui_.container(views_.pdfPageModal)->placement, false);
  ui_.setEnabled(ui_.container(views_.gameWorkspace)->placement,
                 !views_.exitModalOpen);
  ui_.update();
}
void PdfLibrary::confirmPage() {
  const auto &text = ui_.input(pageInput_)->text;
  unsigned page = 0;
  const auto parsed =
      std::from_chars(text.data(), text.data() + text.size(), page);
  if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() ||
      page < 1 || page > pages_) {
    ui_.setLabelText(pageError_, "Enter a whole number from 1 to " +
                                     std::to_string(pages_) + ".");
    return;
  }
  if (goToPage(page))
    closePageDialog();
}
void PdfLibrary::poll(float seconds) {
  if (!built_)
    return;
  if (!viewerOnly_)
    updateSideWindow(ui_, views_, SideWindow::Library, seconds);
  if (views_.exitModalOpen || ui_.activeView() != views_.game)
    closePageDialog();
  if (views_.exitModalOpen && dragging_) {
    dragging_ = false;
    SDL_CaptureMouse(false);
  }
  if (views_.exitModalOpen || ui_.activeView() != views_.game)
    cancelFileDrag();
  if (!session_.inCampaign() || !session_.campaign()) {
    if (!campaignDirectory_.empty() || loading() || visible(library_))
      reset();
    return;
  }
  if (campaignDirectory_ != session_.campaign()->directory) {
    reset();
    campaignDirectory_ = session_.campaign()->directory;
  }
  if (auto result = picker_.poll()) {
    if (!result->error.empty())
      ui_.setLabelText(libraryStatus_, result->error);
    else if (!result->path.empty())
      addFile(std::filesystem::path(
          std::u8string(result->path.begin(), result->path.end())));
    updateControls();
  }
  std::optional<Result> completed;
  if (work_) {
    std::lock_guard lock(work_->mutex);
    completed = std::move(work_->result);
  }
  if (completed) {
    if (worker_.joinable())
      worker_.join();
    work_.reset();
    auto &result = *completed;
    const auto error =
        !result.info ? result.info.error
                     : (!result.raster || !*result.raster
                            ? (result.raster ? result.raster->error
                                             : "Could not render this PDF.")
                            : "");
    if (result.importing) {
      if (!error.empty())
        ui_.setLabelText(libraryStatus_, error);
      else if (auto imported = session_.importPdf(result.source)) {
        selected_ = *imported;
        ui_.setLabelText(libraryStatus_, "PDF added to the campaign.");
      } else
        ui_.setLabelText(libraryStatus_, session_.error());
    } else if (result.relative == document_) {
      if (!error.empty())
        ui_.setLabelText(viewerStatus_, error);
      else {
        if (cachePage(result)) {
          pages_ = result.info.pages;
          displayPage(result.page);
        } else {
          ui_.setLabelText(viewerStatus_, "Could not upload the PDF page.");
        }
      }
    }
    updateControls();
  }
  refreshList();
  prefetch();
  ui_.update();
  if (!viewerOnly_) layoutFiles();
  layoutPage();
  ui_.update();
}
bool PdfLibrary::action(const UIEvent &event) {
  if (ui_.activeView() != views_.game ||
      views_.exitModalOpen)
    return false;
  if (!session_.inCampaign() || !session_.campaign())
    return false;
  if (views_.pdfPageModalOpen) {
    if ((event.type == UIEventType::Click || event.type == UIEventType::Submit) &&
        event.actionId == ConfirmPdfPage)
      confirmPage();
    else if (event.type == UIEventType::Click && event.actionId == CancelPdfPage)
      closePageDialog();
    return true;
  }
  if (event.type != UIEventType::Click)
    return false;
  switch (event.actionId) {
  case OpenPdfPageDialog:
    openPageDialog();
    return true;
  case OpenLibrary:
    if (sideWindow(views_, SideWindow::Library).opened)
      showLibrary(false);
    else
      open();
    return true;
  case CloseLibrary:
    showLibrary(false);
    return true;
  case AddPdf:
    if (session_.mode() == vtt::Mode::DM && !loading()) {
      picker_.open(gpu_.getDevice().getWindow(gpu_.windowId()).pointer(),
                   SDL_ShowOpenFileDialog, CampaignFileDialog::Filter::Pdf);
      updateControls();
    }
    return true;
  case SelectLibraryPdf:
    for (const auto &row : rows_)
      if (event.source == componentRef(ComponentType::Button, row.button)) {
        selected_ = row.asset.path;
        updateControls();
        break;
      }
    return true;
  case ClosePdf:
    closePdf();
    return true;
  default:
    return false;
  }
}
bool PdfLibrary::escape() {
  if (!built_ || ui_.activeView() != views_.game)
    return false;
  if (views_.pdfPageModalOpen) {
    closePageDialog();
    return true;
  }
  if (!draggedFile_.empty()) {
    cancelFileDrag();
    return true;
  }
  if (visible(element_) && !viewerOnly_) {
    closePdf();
    return true;
  }
  if (sideWindow(views_, SideWindow::Library).opened) {
    showLibrary(false);
    return true;
  }
  return false;
}
bool PdfLibrary::pointer(const SDL_Event &event) {
  if (!built_ || ui_.activeView() != views_.game || views_.exitModalOpen ||
      views_.pdfPageModalOpen) {
    cancelFileDrag();
    if (dragging_)
      SDL_CaptureMouse(false);
    dragging_ = false;
    return false;
  }
  if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
    cancelFileDrag();
    dragging_ = false;
    SDL_CaptureMouse(false);
  }
  if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
      event.button.button == SDL_BUTTON_LEFT && visible(library_) &&
      !loading() && !session_.syncingAssets()) {
    const auto hit = ui_.hitTest(event.button.x, event.button.y);
    for (const auto &file : rows_)
      if (ui_.button(file.button)->placement == hit) {
        draggedFile_ = file.asset.path;
        fileDragStart_ = {event.button.x, event.button.y};
        fileDragMoved_ = false;
        SDL_CaptureMouse(true);
        return true;
      }
  }
  if (!draggedFile_.empty() && event.type == SDL_EVENT_MOUSE_MOTION) {
    fileDragMoved_ |= std::hypot(event.motion.x - fileDragStart_.x,
                                 event.motion.y - fileDragStart_.y) >= 5;
    if (fileDragMoved_) {
      const auto workspace = ui_.container(views_.gameWorkspace)->outer;
      ui_.setPlacement(ui_.container(dragPreview_)->placement,
                       {event.motion.x - workspace.x - 24,
                        event.motion.y - workspace.y - 24, 48, 48});
    }
    return true;
  }
  if (!draggedFile_.empty() && event.type == SDL_EVENT_MOUSE_BUTTON_UP &&
      event.button.button == SDL_BUTTON_LEFT) {
    ui_.update();
    const auto path = draggedFile_;
    const auto workspace = ui_.container(views_.gameWorkspace)->content;
    const bool dropped = fileDragMoved_ &&
                         !contains(ui_.container(library_)->outer,
                                   event.button.x, event.button.y) &&
                         contains(workspace, event.button.x, event.button.y);
    const bool doubleClicked =
        !fileDragMoved_ && event.button.clicks == 2 &&
        std::any_of(rows_.begin(), rows_.end(), [&](const auto &file) {
          return file.asset.path == path &&
                 ui_.hitTest(event.button.x, event.button.y) ==
                     ui_.button(file.button)->placement;
        });
    cancelFileDrag();
    if (dropped || doubleClicked) {
      openDocument(path);
      if (dropped && document_ == path) {
        center_ = {event.button.x - workspace.x, event.button.y - workspace.y};
        layoutPage();
      }
    }
    return true;
  }
  if (event.type == SDL_EVENT_MOUSE_BUTTON_UP &&
      event.button.button == SDL_BUTTON_LEFT && event.button.clicks == 2 &&
      visible(library_) && !loading() && !session_.syncingAssets()) {
    const auto hit = ui_.hitTest(event.button.x, event.button.y);
    for (const auto &row : rows_)
      if (ui_.button(row.button)->placement == hit) {
        openDocument(row.asset.path);
        return true;
      }
  }
  if (!visible(element_) || pageTexture_ == INVALID_TEXTURE_ID)
    return false;
  ui_.update();
  const auto paper = ui_.container(element_)->outer;
  const auto hitsPaper = [&](float x, float y) {
    return contains(paper, x, y) &&
           ui_.hitTest(x, y) == ui_.container(element_)->placement;
  };
  if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
      (event.button.button == SDL_BUTTON_LEFT ||
       event.button.button == SDL_BUTTON_MIDDLE) &&
      hitsPaper(event.button.x, event.button.y)) {
    dragging_ = true;
    moved_ = false;
    dragDistance_ = {};
    dragButton_ = event.button.button;
    const float edgeWidth = std::min(60.f, paper.w * .15f);
    clickedEdge_ = event.button.x < paper.x + edgeWidth              ? -1
                   : event.button.x >= paper.x + paper.w - edgeWidth ? 1
                                                                     : 0;
    SDL_CaptureMouse(true);
    return true;
  }
  if (event.type == SDL_EVENT_MOUSE_MOTION && dragging_) {
    dragDistance_.x += event.motion.xrel;
    dragDistance_.y += event.motion.yrel;
    if (!moved_ && std::hypot(dragDistance_.x, dragDistance_.y) >= 5) {
      moved_ = true;
      center_.x += dragDistance_.x;
      center_.y += dragDistance_.y;
    } else if (moved_) {
      center_.x += event.motion.xrel;
      center_.y += event.motion.yrel;
    }
    layoutPage();
    return true;
  }
  if (event.type == SDL_EVENT_MOUSE_BUTTON_UP && dragging_ &&
      event.button.button == dragButton_) {
    dragging_ = false;
    SDL_CaptureMouse(false);
    if (!moved_ && dragButton_ == SDL_BUTTON_LEFT && clickedEdge_ &&
        hitsPaper(event.button.x, event.button.y)) {
      const float edgeWidth = std::min(60.f, paper.w * .15f);
      const bool sameEdge =
          clickedEdge_ < 0 ? event.button.x < paper.x + edgeWidth
                           : event.button.x >= paper.x + paper.w - edgeWidth;
      if (sameEdge)
        turnPage(clickedEdge_);
    }
    return true;
  }
  auto wheelHitsPaper = [&](float x, float y) {
    if (!contains(paper, x, y))
      return false;
    auto hit = ui_.hitTest(x, y);
    while (const auto *element = ui_.element(hit)) {
      if (hit == ui_.container(element_)->placement)
        return true;
      const auto *parent = ui_.container(element->parent);
      if (!parent)
        break;
      hit = parent->placement;
    }
    return false;
  };
  if (event.type == SDL_EVENT_MOUSE_WHEEL &&
      wheelHitsPaper(event.wheel.mouse_x, event.wheel.mouse_y)) {
    const float direction =
        event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.f : 1.f;
    const float steps = direction * event.wheel.y;
    if (!std::isfinite(steps))
      return true;
    const float nextZoom = std::clamp(
        zoom_ * std::pow(1.2f, std::clamp(steps, -50.f, 50.f)), .15f, 8.f);
    const float ratio = nextZoom / zoom_;
    const auto workspace = ui_.container(views_.gameWorkspace)->content;
    const float x = event.wheel.mouse_x - workspace.x;
    const float y = event.wheel.mouse_y - workspace.y;
    center_ = {x + (center_.x - x) * ratio, y + (center_.y - y) * ratio};
    zoom_ = nextZoom;
    layoutPage();
    return true;
  }
  return false;
}
} // namespace app_ui
