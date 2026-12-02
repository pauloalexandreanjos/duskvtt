#pragma once
#include "app_ui.hpp"
#include "campaign_file_dialog.hpp"
#include "campaign_library.hpp"
#include "pdf_document.hpp"
#include <map>
#include <mutex>
#include <set>
#include <thread>

namespace app_ui {
class PdfLibrary {
public:
  PdfLibrary(vtt::Session &session, dusk::ui::UIContext &ui, Views &views,
             dusk::GraphicsContext &gpu)
      : session_(session), ui_(ui), views_(views), gpu_(gpu) {}
  ~PdfLibrary() { reset(); }
  bool build(const dusk::ui::JsonDocument &theme, bool viewerOnly = false);
  bool pageReady() const { return pageTexture_ != dusk::INVALID_TEXTURE_ID && !loading(); }
  std::string_view document() const { return document_; }
  bool action(const dusk::ui::UIEvent &event);
  bool pointer(const SDL_Event &event);
  bool escape();
  void closePageDialog();
  void poll(float seconds = 0);
  void reset();
  void open();
  void openDocument(std::string_view relative);
  bool goToPage(unsigned page);
  void addFile(const std::filesystem::path &source);
  bool loading() const { return bool(work_); }
  unsigned page() const { return page_; }
  unsigned pages() const { return pages_; }
  dusk::ui::ContainerId libraryWindow() const { return library_; }
  dusk::ui::ContainerId tabletopElement() const { return element_; }

private:
  static constexpr unsigned PreviewDimension = 1024, DetailDimension = 3072;
  struct File {
    vtt::CampaignAsset asset;
    dusk::ui::ContainerId cell;
    dusk::ui::ButtonId button;
    dusk::ui::ImageId icon;
    dusk::ui::LabelId caption;
  };
  struct Result {
    bool importing = false;
    std::filesystem::path source;
    std::string relative;
    unsigned page = 1;
    vtt::PdfInfo info;
    std::shared_ptr<vtt::PdfRaster> raster;
    unsigned maxDimension = PreviewDimension;
  };
  struct Work {
    std::mutex mutex;
    std::optional<Result> result;
  };
  struct CachedImage {
    dusk::TextureId texture;
    vtt::Point size;
  };
  struct CachedPage {
    std::optional<CachedImage> preview, detail;
    vtt::Point size;
  };
  void start(Result request);
  void cancelWork();
  void cancelPrefetch();
  void prefetch();
  bool cachePage(const Result &result);
  bool hasCachedPage(unsigned page, unsigned dimension) const;
  void updateResolution();
  void displayPage(unsigned page);
  void trimCache();
  bool inCacheWindow(unsigned page) const;
  void refreshList();
  void layoutFiles();
  void showLibrary(bool show);
  void cancelFileDrag();
  void updateControls();
  void layoutPage();
  void turnPage(int direction);
  void openPageDialog();
  void confirmPage();
  void closePdf();
  void releasePage();
  bool visible(dusk::ui::ContainerId window) const;
  vtt::Session &session_;
  dusk::ui::UIContext &ui_;
  Views &views_;
  dusk::GraphicsContext &gpu_;
  CampaignFileDialog picker_;
  std::jthread worker_;
  std::shared_ptr<Work> work_;
  std::jthread prefetchWorker_;
  std::shared_ptr<Work> prefetchWork_;
  unsigned prefetchPage_ = 0;
  unsigned prefetchDimension_ = PreviewDimension;
  bool detailWanted_ = false;
  static constexpr unsigned CacheRadius = 5;
  std::map<unsigned, CachedPage> pageCache_;
  std::set<std::pair<unsigned, unsigned>> failedPrefetch_;
  std::filesystem::path campaignDirectory_;
  std::vector<vtt::CampaignAsset> files_;
  std::vector<File> rows_;
  std::vector<dusk::ui::ContainerId> groups_;
  dusk::ui::ContainerId library_, list_, element_, statusBox_, dragPreview_;
  dusk::ui::ButtonId add_, close_, pageButton_;
  dusk::ui::InputId pageInput_;
  dusk::ui::LabelId pageError_;
  dusk::ui::LabelId libraryStatus_, empty_, pageLabel_, viewerStatus_;
  dusk::ui::StyleId rowStyle_, fileStyle_, selectedFileStyle_, labelStyle_;
  dusk::ui::ResourceId pageResource_, fileIcon_;
  dusk::ui::ImageId pageImage_;
  dusk::TextureId pageTexture_ = dusk::INVALID_TEXTURE_ID;
  vtt::Point pageSize_{450, 600}, center_, dragDistance_;
  float zoom_ = 1;
  std::string selected_, document_, draggedFile_;
  std::string texturePrefix_ = "pdf-library-page-";
  vtt::Point fileDragStart_;
  bool fileDragMoved_ = false;
  unsigned page_ = 1, pages_ = 0;
  bool dragging_ = false, moved_ = false, built_ = false, viewerOnly_ = false;
  Uint8 dragButton_ = 0;
  int clickedEdge_ = 0;
  float viewportWidth_ = 0, viewportHeight_ = 0, listWidth_ = 0;
};
} // namespace app_ui
