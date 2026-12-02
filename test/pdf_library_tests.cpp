#include "character_sheet_builder.hpp"
#include "character_sheet_view.hpp"
#include "pdf_fixture.hpp"
#include "pdf_library.hpp"
#include <chrono>
#include <gtest/gtest.h>
#include <thread>

using namespace dusk;
using namespace dusk::ui;
class PdfLibraryTest : public testing::Test {
protected:
  JsonDocument theme;
  GraphicsContext gpu;
  UIContext ui;
  app_ui::Views views;
  vtt::Session session;
  std::unique_ptr<app_ui::PdfLibrary> library;
  std::filesystem::path root, source;
  void SetUp() override {
    ASSERT_EQ(enet_initialize(), 0);
    if (!gpu.init(32, 32,
                  std::filesystem::path(PDF_TEST_SOURCE_DIR) /
                      "external/duskui/external/duskgpu/shaders"))
      GTEST_SKIP() << "GPU unavailable: " << SDL_GetError();
    root = std::filesystem::temp_directory_path() /
           ("duskvtt-library-ui-" + std::to_string(SDL_GetTicksNS()));
    ASSERT_TRUE(std::filesystem::create_directory(root));
    source = root / "Campaign guide.pdf";
    writePdfFixture(source);
    ASSERT_TRUE(session.newCampaign("Library Test", 0, root));
    theme.fonts["quest-large"] = INVALID_FONT;
    for (const auto *name : {"default", "alt", "simple", "zoom", "none", "zoom-icon"})
      theme.styles["button"][name] = ui.createStyle();
    for (const auto *name : {"default", "title", "error", "system", "roll"})
      theme.styles["label"][name] = ui.createStyle();
    for (const auto *type : {"input", "combo", "checkbox"})
      theme.styles[type]["default"] = ui.createStyle();
    theme.styles["window"]["default-window"] = ui.createStyle();
    for (const auto *name : {"basic-container", "chat-container", "players-online"})
      theme.styles["container"][name] = ui.createStyle();
    for (const auto *name : {"track", "thumb"})
      theme.styles["scrollbar"][name] = ui.createStyle();
    for (const auto *name : {"close", "arrow-down-left", "minus", "plus", "new", "pdf-icon", "zoom-in", "zoom-out", "noface",
                             "door-open", "door-closed", "map", "hammer", "clipboard",
                             "arrow-up-right", "dice", "dice-cancel", "music-note", "torch"})
      theme.resources[name] =
          ui.createResource(INVALID_TEXTURE_ID, {0, 0, 24, 24});
    for (const auto sides : vtt::AnimatedDiceSides)
      theme.resources["die-d" + std::to_string(sides)] =
          ui.createResource(INVALID_TEXTURE_ID, {0, 0, 48, 48});
    ui.setViewport(1280, 800);
    ASSERT_TRUE(app_ui::build(ui, theme, views));
    library = std::make_unique<app_ui::PdfLibrary>(session, ui, views, gpu);
    ASSERT_TRUE(library->build(theme));
    ASSERT_TRUE(ui.changeView(views.game));
    app_ui::resize(ui, views, 1280, 800);
    app_ui::refresh(ui, views, session);
    library->poll();
  }
  void TearDown() override {
    library.reset();
    session.cancelJoin();
    enet_deinitialize();
    if (!root.empty()) {
      std::error_code ec;
      std::filesystem::remove_all(root, ec);
    }
  }
  template <class Predicate> bool until(Predicate ready) {
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(8);
    do {
      session.poll();
      if (library)
        library->poll(.016f);
      if (ready())
        return true;
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    } while (std::chrono::steady_clock::now() < deadline);
    return false;
  }
  ButtonId button(ContainerId parent, uint32_t action) {
    const auto *container = ui.container(parent);
    for (const auto layer : {Layer::Inner, Layer::Outer}) {
      const auto count =
          layer == Layer::Inner ? container->innerCount : container->outerCount;
      for (size_t i = 0; i < count; ++i) {
        const auto *element =
            ui.element(layer == Layer::Inner ? container->innerElements[i]
                                             : container->outerElements[i]);
        if (element->component.type == ComponentType::Button) {
          const ButtonId id{element->component.index,
                            element->component.generation};
          if (ui.button(id)->actionId == action)
            return id;
        } else if (element->component.type == ComponentType::Container) {
          if (auto found = button(
                  {element->component.index, element->component.generation},
                  action);
              found.valid())
            return found;
        }
      }
    }
    return {};
  }
  ComponentRef control(ContainerId parent, ComponentType type, uint32_t action,
                       std::string_view hint = {}) {
    const auto *container = ui.container(parent);
    for (const auto layer : {Layer::Inner, Layer::Outer}) {
      const auto count =
          layer == Layer::Inner ? container->innerCount : container->outerCount;
      for (size_t i = 0; i < count; ++i) {
        const auto c =
            ui.element(layer == Layer::Inner ? container->innerElements[i]
                                             : container->outerElements[i])
                ->component;
        if (c.type == type) {
          if (type == ComponentType::Input) {
            const auto *p = ui.input({c.index, c.generation});
            if (p->actionId == action &&
                (hint.empty() || p->placeholder == hint))
              return c;
          }
          if (type == ComponentType::Combo &&
              ui.combo({c.index, c.generation})->actionId == action)
            return c;
        }
        if (c.type == ComponentType::Container)
          if (auto found = control({c.index, c.generation}, type, action, hint);
              found.generation)
            return found;
      }
    }
    return {};
  }
  void reveal(ElementId id) {
    ui.update();
    auto parent = ui.element(id)->parent;
    while (const auto *c = ui.container(parent)) {
      const auto snapshot = *c;
      if (snapshot.scrollable) {
        const auto rect = ui.element(id)->rect;
        ui.setScroll(parent, snapshot.scrollX,
                     snapshot.scrollY + rect.y - snapshot.content.y - 10);
        ui.update();
      }
      const auto *placed = ui.element(snapshot.placement);
      if (!placed)
        break;
      parent = placed->parent;
    }
  }
  ImageId pageImage() {
    const auto *paper = ui.container(library->tabletopElement());
    const auto *element = ui.element(paper->innerElements[0]);
    return {element->component.index, element->component.generation};
  }
  LabelId pageCounter() {
    const auto *paper = ui.container(library->tabletopElement());
    const auto *element = ui.element(paper->outerElements[0]);
    return {element->component.index, element->component.generation};
  }
  ContainerId pageDialog() {
    const auto *element =
        ui.element(ui.container(views.pdfPageModal)->innerElements[0]);
    return {element->component.index, element->component.generation};
  }
  InputId pageInput() {
    const auto *dialog = ui.container(pageDialog());
    for (size_t i = 0; i < dialog->outerCount; ++i) {
      const auto component = ui.element(dialog->outerElements[i])->component;
      if (component.type == ComponentType::Input)
        return {component.index, component.generation};
    }
    return {};
  }
  std::string pageError() {
    std::string text;
    const auto *dialog = ui.container(pageDialog());
    for (size_t i = 0; i < dialog->outerCount; ++i) {
      const auto component = ui.element(dialog->outerElements[i])->component;
      if (component.type == ComponentType::Label)
        text = ui.label({component.index, component.generation})->text;
    }
    return text;
  }
  std::optional<TextureId> cachedPage(unsigned page, bool detail = false) {
    return gpu.renderer().textures().findId(
        "pdf-library-page-" + std::to_string(page) + (detail ? "-detail" : ""));
  }
  void zoomPdf(float steps) {
    ui.update();
    const auto paper = ui.container(library->tabletopElement())->outer;
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_WHEEL;
    event.wheel.mouse_x = paper.x + paper.w / 2;
    event.wheel.mouse_y = paper.y + paper.h / 2;
    event.wheel.y = steps;
    ASSERT_TRUE(library->pointer(event));
    ui.update();
  }
  void jumpToPage(unsigned page) {
    click(button(library->tabletopElement(), app_ui::OpenPdfPageDialog));
    ASSERT_TRUE(views.pdfPageModalOpen);
    ui.setInputText(pageInput(), std::to_string(page));
    click(button(views.pdfPageModal, app_ui::ConfirmPdfPage));
    ASSERT_FALSE(views.pdfPageModalOpen);
  }
  void paperClick(float fraction) {
    ui.update();
    const auto paper = ui.container(library->tabletopElement())->outer;
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = paper.x + paper.w * fraction;
    // Target an exposed portion of the edge when a command panel overlaps it.
    bool exposed = false;
    for (float y = 1; y < paper.h; y += 1) {
      event.button.y = paper.y + y;
      if (ui.hitTest(event.button.x, event.button.y) ==
          ui.container(library->tabletopElement())->placement) {
        exposed = true;
        break;
      }
    }
    ASSERT_TRUE(exposed);
    ASSERT_TRUE(library->pointer(event));
    event.type = SDL_EVENT_MOUSE_BUTTON_UP;
    ASSERT_TRUE(library->pointer(event));
    ui.update();
  }
  void settleSidebar() {
    library->poll(.25f);
    ui.update();
  }
  bool shown(ContainerId id) {
    return ui.element(ui.container(id)->placement)->placement.visible;
  }
  void click(ButtonId id, unsigned clicks = 1) {
    library->poll(.25f);
    ASSERT_TRUE(id.valid());
    ui.update();
    const auto rect = ui.element(ui.button(id)->placement)->rect;
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.clicks = clicks;
    event.button.x = rect.x + rect.w / 2;
    event.button.y = rect.y + rect.h / 2;
    ui.processEvent(event);
    event.type = SDL_EVENT_MOUSE_BUTTON_UP;
    ui.processEvent(event);
    for (const auto &action : ui.drainEvents())
      library->action(action);
    library->pointer(event);
    library->poll(.25f);
    ui.update();
  }
};

TEST_F(PdfLibraryTest,
       ImportsAndDoubleClicksOpenPagesWithDragZoomAndNavigation) {
  click(views.openLibrary);
  ASSERT_TRUE(shown(library->libraryWindow()));
  const auto damaged = root / "Damaged.pdf";
  {
    std::ofstream file(damaged);
    file << "%PDF-1.4\nnot a complete document";
  }
  library->addFile(damaged);
  ASSERT_TRUE(until([&] { return !library->loading(); }));
  EXPECT_TRUE(vtt::libraryPdfs(session.assetFiles()).empty());
  library->addFile(source);
  ASSERT_TRUE(until([&] { return !library->loading(); }));
  ASSERT_EQ(vtt::libraryPdfs(session.assetFiles()).size(), 1);
  const auto row = button(library->libraryWindow(), app_ui::SelectLibraryPdf);
  ASSERT_TRUE(row.valid());
  click(row);
  EXPECT_FALSE(shown(library->tabletopElement()));
  click(row, 2);
  EXPECT_TRUE(shown(library->tabletopElement()));
  EXPECT_TRUE(shown(library->libraryWindow()));
  ASSERT_TRUE(until([&] { return !library->loading(); }));
  ASSERT_EQ(library->pages(), 2);
  EXPECT_EQ(library->page(), 1);
  const auto image = pageImage();
  const auto resource = ui.image(image)->resource;
  EXPECT_GT(ui.resource(resource)->source.h, ui.resource(resource)->source.w);
  const auto original = ui.element(ui.image(image)->placement)->rect;
  const auto viewport = ui.container(library->tabletopElement())->content;
  SDL_Event wheel{};
  wheel.type = SDL_EVENT_MOUSE_WHEEL;
  wheel.wheel.mouse_x = viewport.x + viewport.w / 2;
  wheel.wheel.mouse_y = viewport.y + viewport.h / 2;
  wheel.wheel.y = 2;
  EXPECT_TRUE(library->pointer(wheel));
  ui.update();
  EXPECT_GT(ui.element(ui.image(image)->placement)->rect.w, original.w);
  SDL_Event down{};
  down.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  down.button.button = SDL_BUTTON_LEFT;
  down.button.x = wheel.wheel.mouse_x;
  down.button.y = wheel.wheel.mouse_y;
  ASSERT_TRUE(library->pointer(down));
  const auto beforeDrag = ui.element(ui.image(image)->placement)->rect;
  SDL_Event motion{};
  motion.type = SDL_EVENT_MOUSE_MOTION;
  motion.motion.xrel = 40;
  motion.motion.yrel = -20;
  ASSERT_TRUE(library->pointer(motion));
  down.type = SDL_EVENT_MOUSE_BUTTON_UP;
  ASSERT_TRUE(library->pointer(down));
  ui.update();
  EXPECT_FLOAT_EQ(ui.element(ui.image(image)->placement)->rect.x,
                  beforeDrag.x + 40);
  EXPECT_FLOAT_EQ(ui.element(ui.image(image)->placement)->rect.y,
                  beforeDrag.y - 20);
  EXPECT_EQ(library->page(), 1);
  EXPECT_EQ(ui.label(pageCounter())->text, "1 / 2");
  const auto counterRect = ui.element(ui.label(pageCounter())->placement)->rect;
  const auto paper = ui.container(library->tabletopElement())->outer;
  EXPECT_LT(counterRect.y + counterRect.h, paper.y);
  EXPECT_FLOAT_EQ(counterRect.x + counterRect.w / 2, paper.x + paper.w / 2);
  EXPECT_FALSE(ui.container(library->tabletopElement())->style.valid());
  EXPECT_FALSE(ui.container(library->tabletopElement())->resizable);
  // Zoom out again so both paper edges are visible for page turning.
  wheel.wheel.y = -2;
  EXPECT_TRUE(library->pointer(wheel));
  ui.update();
  EXPECT_NEAR(ui.element(ui.image(image)->placement)->rect.w, original.w, .01f);
  // The dock now covers the left board area; close it to expose the paper edges.
  click(views.libraryClose);
  paperClick(.02f); // Already on the first page.
  EXPECT_FALSE(library->loading());
  paperClick(.5f); // The center never turns a page.
  EXPECT_FALSE(library->loading());
  wheel.wheel.y = 1;
  ASSERT_TRUE(library->pointer(wheel));
  ui.update();
  const float zoomedWidth = ui.element(ui.image(image)->placement)->rect.w;
  EXPECT_GT(zoomedWidth, original.w);
  const auto beforePage = ui.container(library->tabletopElement())->outer;
  paperClick(.98f);
  ASSERT_TRUE(until([&] { return !library->loading(); }));
  EXPECT_EQ(library->page(), 2);
  EXPECT_EQ(ui.label(pageCounter())->text, "2 / 2");
  EXPECT_EQ(ui.image(image)->resource, resource);
  EXPECT_GT(ui.resource(resource)->source.w, ui.resource(resource)->source.h);
  const auto afterPage = ui.container(library->tabletopElement())->outer;
  EXPECT_NEAR(afterPage.x + afterPage.w / 2, beforePage.x + beforePage.w / 2,
              .01f);
  EXPECT_NEAR(afterPage.y + afterPage.h / 2, beforePage.y + beforePage.h / 2,
              .01f);
  paperClick(.98f); // Already on the last page.
  EXPECT_FALSE(library->loading());
  paperClick(.02f);
  ASSERT_TRUE(until([&] { return !library->loading(); }));
  EXPECT_EQ(library->page(), 1);
  EXPECT_EQ(ui.label(pageCounter())->text, "1 / 2");
  EXPECT_NEAR(ui.element(ui.image(image)->placement)->rect.w, zoomedWidth,
              .01f);
  library->open();
  settleSidebar();
  EXPECT_TRUE(library->escape());
  settleSidebar();
  EXPECT_FALSE(shown(library->tabletopElement()));
  EXPECT_TRUE(shown(library->libraryWindow()));
  EXPECT_TRUE(library->escape());
  settleSidebar();
  EXPECT_FALSE(shown(library->libraryWindow()));
  EXPECT_FALSE(library->escape());
  library->open();
  settleSidebar();
  EXPECT_TRUE(shown(library->libraryWindow()));
  EXPECT_TRUE(library->escape());
  settleSidebar();
  EXPECT_FALSE(shown(library->libraryWindow()));
}

TEST_F(PdfLibraryTest, ClosingDuringLoadIsSafeAndExitModalBlocksInteraction) {
  ASSERT_TRUE(session.importPdf(source));
  library->open();
  settleSidebar();
  library->poll();
  const auto relative = vtt::libraryPdfs(session.assetFiles())[0].path;
  library->openDocument(relative);
  EXPECT_TRUE(library->loading());
  library->reset();
  EXPECT_FALSE(library->loading());
  EXPECT_FALSE(shown(library->tabletopElement()));
  EXPECT_FALSE(shown(library->libraryWindow()));
  library->open();
  settleSidebar();
  library->openDocument(relative);
  ASSERT_TRUE(until([&] { return !library->loading(); }));
  const auto rect = ui.container(library->tabletopElement())->content;
  app_ui::showExitModal(ui, views, true);
  SDL_Event wheel{};
  wheel.type = SDL_EVENT_MOUSE_WHEEL;
  wheel.wheel.mouse_x = rect.x + rect.w / 2;
  wheel.wheel.mouse_y = rect.y + 10;
  wheel.wheel.y = 1;
  EXPECT_FALSE(library->pointer(wheel));
  app_ui::showExitModal(ui, views, false);
  EXPECT_TRUE(library->pointer(wheel));
}

TEST_F(PdfLibraryTest, PlayerCanViewSyncedDocumentsAndCannotAddFiles) {
  vtt::Session host;
  std::filesystem::create_directory(root / "host");
  std::filesystem::create_directory(root / "client");
  ASSERT_TRUE(host.newCampaign("Remote Library", 0, root / "host"));
  const auto path = host.importPdf(source);
  ASSERT_TRUE(path);
  ASSERT_TRUE(host.startServer());
  session.cancelJoin();
  ASSERT_TRUE(session.join("Alice", "127.0.0.1:" + std::to_string(host.port()),
                           root / "client"));
  ASSERT_TRUE(until([&] {
    host.poll();
    return session.inCampaign() && !session.assetFiles().empty();
  }));
  app_ui::refresh(ui, views, session);
  EXPECT_TRUE(ui.button(views.openLibrary)->enabled);
  click(views.openLibrary);
  const auto add = button(library->libraryWindow(), app_ui::AddPdf);
  EXPECT_FALSE(ui.element(ui.button(add)->placement)->placement.visible);
  library->addFile(source);
  EXPECT_FALSE(library->loading());
  library->openDocument(*path);
  ASSERT_TRUE(until([&] {
    host.poll();
    return !library->loading();
  }));
  EXPECT_EQ(library->pages(), 2);
  EXPECT_TRUE(shown(library->tabletopElement()));
  click(button(library->tabletopElement(), app_ui::OpenPdfPageDialog));
  ASSERT_TRUE(views.pdfPageModalOpen);
  ui.setInputText(pageInput(), "2");
  click(button(views.pdfPageModal, app_ui::ConfirmPdfPage));
  ASSERT_TRUE(until([&] {
    host.poll();
    return !library->loading();
  }));
  EXPECT_EQ(library->page(), 2);
}

TEST_F(PdfLibraryTest,
       PageDialogValidatesInputAndNavigatesIncludingFirstAndLastPage) {
  const auto path = session.importPdf(source);
  ASSERT_TRUE(path);
  library->poll();
  library->openDocument(*path);
  ASSERT_TRUE(until([&] { return !library->loading(); }));
  const auto opener =
      button(library->tabletopElement(), app_ui::OpenPdfPageDialog);
  click(opener);
  ASSERT_TRUE(views.pdfPageModalOpen);
  EXPECT_TRUE(shown(views.pdfPageModal));
  EXPECT_EQ(ui.input(pageInput())->text, "1");
  EXPECT_TRUE(pageError().empty());
  const auto confirm = button(views.pdfPageModal, app_ui::ConfirmPdfPage);
  for (const auto *invalid : {"", "abc", "1abc", "1.5", "-1", "0", "3", "+1",
                              "999999999999999999999999999999999999"}) {
    SCOPED_TRACE(invalid);
    ui.setInputText(pageInput(), invalid);
    click(confirm);
    EXPECT_TRUE(views.pdfPageModalOpen);
    EXPECT_EQ(library->page(), 1);
    EXPECT_FALSE(library->loading());
    EXPECT_EQ(ui.input(pageInput())->text, invalid);
    EXPECT_EQ(pageError(), "Enter a whole number from 1 to 2.");
  }
  ui.setInputText(pageInput(), "2");
  click(confirm);
  EXPECT_FALSE(views.pdfPageModalOpen);
  EXPECT_TRUE(library->loading());
  EXPECT_FALSE(ui.button(opener)->enabled);
  ASSERT_TRUE(until([&] { return !library->loading(); }));
  EXPECT_EQ(library->page(), 2);
  EXPECT_EQ(ui.label(pageCounter())->text, "2 / 2");
  click(opener);
  ASSERT_TRUE(views.pdfPageModalOpen);
  EXPECT_EQ(ui.input(pageInput())->text, "2");
  EXPECT_TRUE(pageError().empty());
  // Enter in the input submits the same action as Confirm.
  const auto inputRect = ui.element(ui.input(pageInput())->placement)->rect;
  SDL_Event event{};
  event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  event.button.button = SDL_BUTTON_LEFT;
  event.button.x = inputRect.x + 20;
  event.button.y = inputRect.y + inputRect.h / 2;
  ui.processEvent(event);
  event.type = SDL_EVENT_MOUSE_BUTTON_UP;
  ui.processEvent(event);
  ui.setInputText(pageInput(), "1");
  event = {};
  event.type = SDL_EVENT_KEY_DOWN;
  event.key.key = SDLK_RETURN;
  ui.processEvent(event);
  bool submitted = false;
  for (const auto &action : ui.drainEvents()) {
    submitted |= action.type == UIEventType::Submit &&
                 action.actionId == app_ui::ConfirmPdfPage;
    library->action(action);
  }
  EXPECT_TRUE(submitted);
  EXPECT_FALSE(views.pdfPageModalOpen);
  ASSERT_TRUE(until([&] { return !library->loading(); }));
  EXPECT_EQ(library->page(), 1);
  // Confirming the current page avoids a redundant render.
  click(opener);
  click(confirm);
  EXPECT_FALSE(views.pdfPageModalOpen);
  EXPECT_FALSE(library->loading());
}

TEST_F(PdfLibraryTest, PageDialogCancelEscapeResizeAndExitPreserveTheDocument) {
  const auto path = session.importPdf(source);
  ASSERT_TRUE(path);
  library->poll();
  library->openDocument(*path);
  ASSERT_TRUE(until([&] { return !library->loading(); }));
  const auto original = ui.container(library->tabletopElement())->outer;
  const auto opener =
      button(library->tabletopElement(), app_ui::OpenPdfPageDialog);
  click(opener);
  ASSERT_TRUE(views.pdfPageModalOpen);
  EXPECT_FALSE(ui.element(ui.container(views.gameWorkspace)->placement)
                   ->placement.enabled);
  EXPECT_NE(ui.hitTest(5, 5), ElementId{});
  ui.setInputText(pageInput(), "2");
  SDL_Event wheel{};
  wheel.type = SDL_EVENT_MOUSE_WHEEL;
  wheel.wheel.mouse_x = original.x + original.w / 2;
  wheel.wheel.mouse_y = original.y + original.h / 2;
  wheel.wheel.y = 2;
  EXPECT_FALSE(library->pointer(wheel));
  click(button(views.pdfPageModal, app_ui::CancelPdfPage));
  EXPECT_FALSE(views.pdfPageModalOpen);
  EXPECT_TRUE(shown(library->tabletopElement()));
  EXPECT_EQ(library->page(), 1);
  EXPECT_FALSE(library->loading());
  EXPECT_TRUE(ui.element(ui.container(views.gameWorkspace)->placement)
                  ->placement.enabled);
  const auto unchanged = ui.container(library->tabletopElement())->outer;
  EXPECT_FLOAT_EQ(unchanged.x, original.x);
  EXPECT_FLOAT_EQ(unchanged.y, original.y);
  EXPECT_FLOAT_EQ(unchanged.w, original.w);
  click(opener);
  EXPECT_TRUE(library->escape());
  settleSidebar();
  EXPECT_FALSE(views.pdfPageModalOpen);
  EXPECT_TRUE(shown(library->tabletopElement()));
  EXPECT_FALSE(shown(library->libraryWindow()));
  click(opener);
  app_ui::resize(ui, views, 900, 600);
  library->poll();
  EXPECT_TRUE(views.pdfPageModalOpen);
  EXPECT_FALSE(ui.element(ui.container(views.gameWorkspace)->placement)
                   ->placement.enabled);
  EXPECT_FLOAT_EQ(ui.container(views.pdfPageModal)->outer.w, 900);
  EXPECT_FLOAT_EQ(ui.container(views.pdfPageModal)->outer.h, 600);
  const auto dialog = ui.container(pageDialog())->outer;
  EXPECT_FLOAT_EQ(dialog.x + dialog.w / 2, 450);
  EXPECT_FLOAT_EQ(dialog.y + dialog.h / 2, 300);
  app_ui::showExitModal(ui, views, true);
  library->poll();
  EXPECT_FALSE(views.pdfPageModalOpen);
  EXPECT_FALSE(ui.element(ui.container(views.gameWorkspace)->placement)
                   ->placement.enabled);
  app_ui::showExitModal(ui, views, false);
  EXPECT_TRUE(ui.element(ui.container(views.gameWorkspace)->placement)
                  ->placement.enabled);
  EXPECT_TRUE(shown(library->tabletopElement()));
}

TEST_F(PdfLibraryTest, CachesFivePagesEachSideAndTurnsCachedPagesImmediately) {
  writePdfFixture(source, "Many pages", 18);
  const auto path = session.importPdf(source);
  ASSERT_TRUE(path);
  library->poll();
  library->openDocument(*path);
  ASSERT_TRUE(until([&] { return !library->loading(); }));
  ASSERT_EQ(library->pages(), 18);
  const auto resource = ui.image(pageImage())->resource;
  const auto firstTexture = ui.resource(resource)->texture;
  ASSERT_TRUE(until([&] { return cachedPage(6).has_value(); }));
  EXPECT_FALSE(library->loading()); // Prefetch leaves navigation enabled.
  EXPECT_TRUE(
      ui.button(button(library->tabletopElement(), app_ui::OpenPdfPageDialog))
          ->enabled);
  for (unsigned page = 1; page <= 18; ++page)
    EXPECT_EQ(cachedPage(page).has_value(), page <= 6) << page;
  EXPECT_EQ(ui.resource(resource)->texture, firstTexture);
  jumpToPage(8); // Outside the initial cache, requested ahead of prefetch.
  ASSERT_TRUE(until([&] { return !library->loading(); }));
  ASSERT_EQ(library->page(), 8);
  ASSERT_TRUE(until([&] {
    for (unsigned page = 3; page <= 13; ++page)
      if (!cachedPage(page))
        return false;
    return true;
  }));
  for (unsigned page = 1; page <= 18; ++page)
    EXPECT_EQ(cachedPage(page).has_value(), page >= 3 && page <= 13) << page;
  const auto seventh = cachedPage(7), eighth = cachedPage(8),
             ninth = cachedPage(9);
  paperClick(.98f);
  EXPECT_EQ(library->page(), 9);
  EXPECT_FALSE(library->loading());
  EXPECT_EQ(ui.resource(resource)->texture, ninth);
  EXPECT_FALSE(cachedPage(3)); // Sliding window evicts the oldest page.
  paperClick(.02f);
  EXPECT_EQ(library->page(), 8);
  EXPECT_FALSE(library->loading());
  EXPECT_EQ(ui.resource(resource)->texture, eighth);
  jumpToPage(7);
  EXPECT_EQ(library->page(), 7);
  EXPECT_FALSE(library->loading());
  EXPECT_EQ(ui.resource(resource)->texture, seventh);
  EXPECT_EQ(ui.image(pageImage())->resource, resource);
  jumpToPage(18);
  ASSERT_TRUE(until([&] { return !library->loading(); }));
  ASSERT_TRUE(until([&] { return cachedPage(13).has_value(); }));
  for (unsigned page = 1; page <= 18; ++page)
    EXPECT_EQ(cachedPage(page).has_value(), page >= 13) << page;
  library->reset();
  for (unsigned page = 1; page <= 18; ++page)
    EXPECT_FALSE(cachedPage(page)) << page;
}

TEST_F(PdfLibraryTest,
       DocumentChangesAndClosingCancelPrefetchAndDiscardOldPages) {
  writePdfFixture(source, "First document", 18);
  const auto first = session.importPdf(source);
  const auto secondSource = root / "Second.pdf";
  writePdfFixture(secondSource, "Second document");
  const auto second = session.importPdf(secondSource);
  ASSERT_TRUE(first);
  ASSERT_TRUE(second);
  library->poll();
  library->openDocument(*first);
  ASSERT_TRUE(until([&] { return cachedPage(3).has_value(); }));
  library->openDocument(*second); // Cancels pending first-document prefetch.
  EXPECT_FALSE(cachedPage(1));
  EXPECT_FALSE(cachedPage(2));
  EXPECT_FALSE(cachedPage(3));
  ASSERT_TRUE(until([&] { return !library->loading(); }));
  EXPECT_EQ(library->pages(), 2);
  EXPECT_EQ(library->page(), 1);
  EXPECT_TRUE(cachedPage(1));
  ASSERT_TRUE(until([&] { return cachedPage(2).has_value(); }));
  EXPECT_FALSE(cachedPage(3));
  jumpToPage(2);
  EXPECT_FALSE(library->loading());
  EXPECT_EQ(library->page(), 2);
  // Live asset replacement invalidates pages even when the path is unchanged.
  writePdfFixture(session.campaign()->directory / "assets" / *second,
                  "Updated document", 4);
  ASSERT_TRUE(session.refreshAssets());
  library->poll();
  EXPECT_FALSE(cachedPage(1));
  EXPECT_FALSE(cachedPage(2));
  ASSERT_TRUE(until([&] { return !library->loading(); }));
  EXPECT_EQ(library->pages(), 4);
  EXPECT_EQ(library->page(), 1);
  library->openDocument(*first);
  ASSERT_TRUE(until([&] { return !library->loading(); }));
  jumpToPage(18); // Foreground request interrupts background rendering.
  EXPECT_TRUE(library->loading());
  EXPECT_TRUE(library->escape());
  settleSidebar(); // Closing cancels both workers.
  for (int i = 0; i < 10; ++i)
    library->poll();
  EXPECT_FALSE(library->loading());
  EXPECT_FALSE(shown(library->tabletopElement()));
  for (unsigned page = 1; page <= 18; ++page)
    EXPECT_FALSE(cachedPage(page)) << page;
}

TEST_F(PdfLibraryTest,
       PreviewAndDetailSwitchWithoutMovingThePaperOrBlockingInput) {
  // These dimensions round differently at 1024 and 3072 pixels.
  auto fixture = pdfFixture();
  const auto box = fixture.find("300 400");
  ASSERT_NE(box, std::string::npos);
  fixture.replace(box, 7, "301 401");
  {
    std::ofstream output(source, std::ios::binary);
    output << fixture;
  }
  const auto path = session.importPdf(source);
  ASSERT_TRUE(path);
  library->poll();
  library->openDocument(*path);
  ASSERT_TRUE(until([&] { return cachedPage(2).has_value(); }));
  const auto resource = ui.image(pageImage())->resource;
  const auto preview = cachedPage(1);
  EXPECT_EQ(ui.image(pageImage())->sampler, SamplerMode::Linear);
  EXPECT_EQ(ui.resource(resource)->texture, preview);
  EXPECT_FLOAT_EQ(ui.resource(resource)->source.h, 1024);
  EXPECT_FALSE(cachedPage(1, true));
  zoomPdf(1); // Still fits inside the window.
  library->poll();
  EXPECT_EQ(ui.resource(resource)->texture, preview);
  EXPECT_FALSE(cachedPage(1, true));
  zoomPdf(1); // The page now exceeds the viewport.
  const auto zoomed = ui.container(library->tabletopElement())->outer;
  EXPECT_EQ(ui.resource(resource)->texture,
            preview); // Kept until detail arrives.
  EXPECT_FALSE(library->loading());
  EXPECT_TRUE(
      ui.button(button(library->tabletopElement(), app_ui::OpenPdfPageDialog))
          ->enabled);
  ASSERT_TRUE(until([&] { return cachedPage(1, true).has_value(); }));
  EXPECT_EQ(ui.resource(resource)->texture, cachedPage(1, true));
  EXPECT_FLOAT_EQ(ui.resource(resource)->source.h, 3072);
  ui.buildRenderCommands();
  bool linearPage = false;
  for (const auto &command : ui.commands())
    if (command.type == CommandType::DrawSprite && command.resource == resource)
      linearPage = command.sampler == SamplerMode::Linear;
  EXPECT_TRUE(linearPage);
  const auto sharp = ui.container(library->tabletopElement())->outer;
  EXPECT_FLOAT_EQ(sharp.x, zoomed.x);
  EXPECT_FLOAT_EQ(sharp.y, zoomed.y);
  EXPECT_FLOAT_EQ(sharp.w, zoomed.w);
  EXPECT_FLOAT_EQ(sharp.h, zoomed.h);
  EXPECT_FALSE(library->loading());
  ASSERT_TRUE(until([&] { return cachedPage(2, true).has_value(); }));
  paperClick(.98f); // Nearby pages cache both variants when zoomed in.
  EXPECT_EQ(library->page(), 2);
  EXPECT_FALSE(library->loading());
  EXPECT_EQ(ui.resource(resource)->texture, cachedPage(2, true));
  const auto detail = cachedPage(2, true);
  zoomPdf(-2);
  EXPECT_EQ(ui.resource(resource)->texture, cachedPage(2));
  EXPECT_FLOAT_EQ(ui.resource(resource)->source.w, 1024);
  library->poll();
  EXPECT_EQ(ui.resource(resource)->texture, cachedPage(2));
  zoomPdf(2);
  EXPECT_EQ(ui.resource(resource)->texture,
            detail); // Reuses the cached detail.
  EXPECT_EQ(ui.image(pageImage())->resource, resource);
  EXPECT_TRUE(library->escape());
  settleSidebar();
  for (const auto page : {1u, 2u}) {
    EXPECT_FALSE(cachedPage(page));
    EXPECT_FALSE(cachedPage(page, true));
  }
}

TEST_F(PdfLibraryTest, ResolutionAdaptsToResizeAndCancelsUnneededDetailWork) {
  const auto path = session.importPdf(source);
  ASSERT_TRUE(path);
  library->poll();
  library->openDocument(*path);
  ASSERT_TRUE(until([&] { return !library->loading(); }));
  const auto resource = ui.image(pageImage())->resource;
  zoomPdf(2);
  library->poll(); // Starts a detail render ahead of neighboring previews.
  EXPECT_FALSE(library->loading());
  zoomPdf(-2); // Cancels detail while keeping the preview usable.
  ASSERT_TRUE(until([&] { return cachedPage(2).has_value(); }));
  EXPECT_FALSE(cachedPage(1, true));
  EXPECT_EQ(ui.resource(resource)->texture, cachedPage(1));
  app_ui::resize(ui, views, 2560, 1600);
  library->poll();
  ASSERT_TRUE(until([&] { return cachedPage(1, true).has_value(); }));
  EXPECT_EQ(ui.resource(resource)->texture, cachedPage(1, true));
  app_ui::resize(ui, views, 900, 600);
  library->poll();
  EXPECT_EQ(ui.resource(resource)->texture, cachedPage(1));
  EXPECT_FALSE(library->loading());
  zoomPdf(2);
  EXPECT_EQ(ui.resource(resource)->texture, cachedPage(1, true));
  library->reset();
  library->poll();
  for (const auto page : {1u, 2u}) {
    EXPECT_FALSE(cachedPage(page));
    EXPECT_FALSE(cachedPage(page, true));
  }
}

TEST_F(PdfLibraryTest, EdgeDragDoesNotTurnPagesAndZoomOnlyTargetsPaper) {
  ASSERT_TRUE(session.importPdf(source));
  library->open();
  settleSidebar();
  library->openDocument(vtt::libraryPdfs(session.assetFiles())[0].path);
  ASSERT_TRUE(until([&] { return !library->loading(); }));
  const auto paper = ui.container(library->tabletopElement())->outer;
  SDL_Event event{};
  event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  event.button.button = SDL_BUTTON_LEFT;
  event.button.x = paper.x + paper.w - 5;
  event.button.y = paper.y + paper.h / 2;
  ASSERT_TRUE(library->pointer(event));
  SDL_Event motion{};
  motion.type = SDL_EVENT_MOUSE_MOTION;
  motion.motion.xrel = -25;
  motion.motion.yrel = 15;
  ASSERT_TRUE(library->pointer(motion));
  event.type = SDL_EVENT_MOUSE_BUTTON_UP;
  event.button.x -= 25;
  event.button.y += 15;
  ASSERT_TRUE(library->pointer(event));
  ui.update();
  EXPECT_FALSE(library->loading());
  EXPECT_EQ(library->page(), 1);
  const auto moved = ui.container(library->tabletopElement())->outer;
  EXPECT_FLOAT_EQ(moved.x, paper.x - 25);
  EXPECT_FLOAT_EQ(moved.y, paper.y + 15);
  event = {};
  event.type = SDL_EVENT_MOUSE_WHEEL;
  event.wheel.mouse_x = moved.x - 10;
  event.wheel.mouse_y = moved.y + moved.h / 2;
  event.wheel.y = 1;
  EXPECT_FALSE(library->pointer(event));
  event.wheel.mouse_x = moved.x + moved.w / 4;
  event.wheel.mouse_y = moved.y + moved.h / 4;
  event.wheel.direction = SDL_MOUSEWHEEL_FLIPPED;
  ASSERT_TRUE(library->pointer(event));
  ui.update();
  const auto zoomed = ui.container(library->tabletopElement())->outer;
  EXPECT_NEAR(zoomed.w, moved.w / 1.2f, .01f);
  EXPECT_NEAR((event.wheel.mouse_x - zoomed.x) / zoomed.w, .25f, .001f);
  EXPECT_NEAR((event.wheel.mouse_y - zoomed.y) / zoomed.h, .25f, .001f);
  EXPECT_FLOAT_EQ(ui.element(ui.image(pageImage())->placement)->rect.w,
                  zoomed.w);
  EXPECT_FLOAT_EQ(ui.element(ui.image(pageImage())->placement)->rect.h,
                  zoomed.h);
  // Command/chat panels draw above tabletop elements and keep their input.
  const auto chat = ui.container(views.chat)->outer;
  const float left = std::max(chat.x, zoomed.x);
  const float right = std::min(chat.x + chat.w, zoomed.x + zoomed.w);
  const float top = std::max(chat.y, zoomed.y);
  const float bottom = std::min(chat.y + chat.h, zoomed.y + zoomed.h);
  ASSERT_GT(right, left);
  ASSERT_GT(bottom, top);
  event.wheel.mouse_x = (left + right) / 2;
  event.wheel.mouse_y = (top + bottom) / 2;
  EXPECT_FALSE(library->pointer(event));
  // A resized application keeps the element centered relative to its old
  // position.
  app_ui::resize(ui, views, 1440, 900);
  library->poll();
  const auto resized = ui.container(library->tabletopElement())->outer;
  EXPECT_NEAR(resized.x + resized.w / 2, zoomed.x + zoomed.w / 2 + 80, .01f);
  EXPECT_NEAR(resized.y + resized.h / 2, zoomed.y + zoomed.h / 2 + 50, .01f);
  EXPECT_NEAR(resized.w / resized.h, paper.w / paper.h, .001f);
}

TEST_F(PdfLibraryTest, DockedLibraryTogglesWrapsFilenamesAndScrollsIconGrid) {
  const auto directory = session.campaign()->directory / "assets/library";
  ASSERT_TRUE(std::filesystem::create_directories(directory));
  for (unsigned i = 0; i < 70; ++i)
    writePdfFixture(directory /
                        ("Long campaign guide and character reference " +
                         std::to_string(i) + ".pdf"),
                    "Guide " + std::to_string(i));
  ASSERT_TRUE(session.refreshAssets());
  click(views.openLibrary);
  library->poll(.25f);
  EXPECT_TRUE(shown(library->libraryWindow()));
  const auto libraryPlacement =
      ui.container(library->libraryWindow())->placement;
  for (const auto size : {vtt::Point{1280, 800}, vtt::Point{900, 600}}) {
    app_ui::resize(ui, views, size.x, size.y);
    library->poll(.25f);
    const auto panel = ui.container(library->libraryWindow())->outer;
    const auto chat = ui.container(views.chat)->outer;
    EXPECT_FLOAT_EQ(panel.x, -12);
    EXPECT_FLOAT_EQ(panel.y, 54);
    EXPECT_FLOAT_EQ(panel.y + panel.h, chat.y - 8);
    EXPECT_FLOAT_EQ(panel.x + panel.w, chat.x + chat.w);
  }
  app_ui::resize(ui, views, 1280, 800);
  library->poll(.25f);
  const auto first = button(library->libraryWindow(), app_ui::SelectLibraryPdf);
  ASSERT_TRUE(first.valid());
  EXPECT_TRUE(ui.button(first)->text.empty());
  const auto cellId = ui.element(ui.button(first)->placement)->parent;
  const auto *cell = ui.container(cellId);
  const auto *icon = ui.element(cell->innerElements[1]);
  const auto *caption = ui.element(cell->innerElements[2]);
  ASSERT_EQ(icon->component.type, ComponentType::Image);
  ASSERT_EQ(caption->component.type, ComponentType::Label);
  const LabelId captionId{caption->component.index,
                          caption->component.generation};
  EXPECT_NE(ui.label(captionId)->text.find('\n'), std::string::npos);
  EXPECT_GE(caption->rect.y, icon->rect.y + icon->rect.h);
  EXPECT_LE(caption->rect.w, cell->width);
  const auto group = ui.element(cell->placement)->parent;
  const auto list = ui.element(ui.container(group)->placement)->parent;
  EXPECT_FLOAT_EQ(ui.container(list)->outer.w, ui.container(views.library)->content.w);
  EXPECT_FLOAT_EQ(ui.container(list)->outer.h, ui.container(views.library)->content.h);
  ASSERT_GT(ui.container(list)->scrollMaxY, 0);
  ui.setScroll(list, 0, std::numeric_limits<float>::max());
  ui.update();
  EXPECT_GT(ui.container(list)->scrollY, 0);
  ui.setContainerSize(library->libraryWindow(), 380,
                      ui.container(library->libraryWindow())->height);
  library->poll(.25f);
  EXPECT_GT(ui.container(cellId)->width, 100);
  click(views.openLibrary);
  settleSidebar();
  EXPECT_FALSE(ui.element(libraryPlacement)->placement.visible);
  click(views.openLibrary);
  EXPECT_TRUE(ui.element(libraryPlacement)->placement.visible);
  click(views.libraryClose);
  settleSidebar();
  EXPECT_FALSE(ui.element(libraryPlacement)->placement.visible);
  EXPECT_TRUE(
      ui.element(ui.button(views.openLibrary)->placement)->placement.visible);
}

TEST_F(PdfLibraryTest,
       DraggingAFileOutOpensAtDropWhileInsideAndCancelledDragsDoNot) {
  ASSERT_TRUE(session.importPdf(source));
  library->open();
  settleSidebar();
  library->poll();
  const auto file = button(library->libraryWindow(), app_ui::SelectLibraryPdf);
  ASSERT_TRUE(file.valid());
  auto dispatch = [&](SDL_Event event) {
    ui.processEvent(event);
    for (const auto &action : ui.drainEvents())
      library->action(action);
    library->pointer(event);
    ui.update();
  };
  auto begin = [&] {
    const auto rect = ui.element(ui.button(file)->placement)->rect;
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = rect.x + rect.w / 2;
    event.button.y = rect.y + 30;
    dispatch(event);
    return event;
  };
  auto finish = [&](SDL_Event event, float x, float y) {
    SDL_Event motion{};
    motion.type = SDL_EVENT_MOUSE_MOTION;
    motion.motion.x = x;
    motion.motion.y = y;
    motion.motion.xrel = x - event.button.x;
    motion.motion.yrel = y - event.button.y;
    dispatch(motion);
    event.type = SDL_EVENT_MOUSE_BUTTON_UP;
    event.button.x = x;
    event.button.y = y;
    dispatch(event);
  };
  auto event = begin();
  finish(event, event.button.x + 10, event.button.y + 10);
  EXPECT_FALSE(library->loading());
  EXPECT_FALSE(shown(library->tabletopElement()));
  event = begin();
  finish(event, 620, 400);
  ASSERT_TRUE(until([&] { return !library->loading(); }));
  EXPECT_EQ(library->pages(), 2);
  EXPECT_TRUE(shown(library->libraryWindow()));
  const auto paper = ui.container(library->tabletopElement())->outer;
  EXPECT_NEAR(paper.x + paper.w / 2, 620, .01f);
  EXPECT_NEAR(paper.y + paper.h / 2, 400, .01f);
  click(views.openLibrary);
  EXPECT_FALSE(shown(library->libraryWindow()));
  EXPECT_TRUE(shown(library->tabletopElement()));
  EXPECT_TRUE(library->escape());
  settleSidebar();
  EXPECT_FALSE(shown(library->libraryWindow()));
  EXPECT_FALSE(shown(library->tabletopElement()));
  library->open();
  settleSidebar();
  event = begin();
  SDL_Event lost{};
  lost.type = SDL_EVENT_WINDOW_FOCUS_LOST;
  dispatch(lost);
  finish(event, 620, 400);
  EXPECT_FALSE(library->loading());
  EXPECT_FALSE(shown(library->tabletopElement()));
  event = begin();
  EXPECT_TRUE(library->escape());
  settleSidebar();
  finish(event, 620, 400);
  EXPECT_FALSE(library->loading());
  EXPECT_FALSE(shown(library->tabletopElement()));
  event = begin();
  app_ui::showExitModal(ui, views, true);
  library->poll();
  app_ui::showExitModal(ui, views, false);
  finish(event, 620, 400);
  EXPECT_FALSE(library->loading());
  EXPECT_FALSE(shown(library->tabletopElement()));
}

TEST_F(PdfLibraryTest, CharacterBuilderEditsOnlyLayoutAndDefaultsThroughTheUi) {
  const auto pdf = session.importPdf(source);
  ASSERT_TRUE(pdf);
  library->poll();
  library->openDocument(*pdf);
  ASSERT_TRUE(until([&] { return library->pageReady(); }));
  const auto tabletopResource = ui.image(pageImage())->resource;
  const auto tabletopTexture = ui.resource(tabletopResource)->texture;

  app_ui::CharacterSheetBuilder builder(session, ui, views, gpu);
  ASSERT_TRUE(builder.build(theme));
  builder.resize(1280, 800);
  auto act = [&](uint32_t action) {
    EXPECT_TRUE(builder.action({UIEventType::Click, {}, action}));
    ui.update();
  };
  act(app_ui::OpenCharacterBuilder);
  ASSERT_TRUE(builder.active());
  ASSERT_TRUE(until([&] {
    builder.poll();
    return builder.viewer().pageReady();
  }));
  const auto rendered =
      ui.element(
            ui.container(builder.viewer().tabletopElement())->innerElements[0])
          ->component;
  const auto previewResource =
      ui.image({rendered.index, rendered.generation})->resource;
  EXPECT_NE(ui.resource(previewResource)->texture, tabletopTexture);
  EXPECT_EQ(ui.resource(tabletopResource)->texture, tabletopTexture);
  EXPECT_NE(gpu.renderer().textures().access(tabletopTexture).getTexture(),
            nullptr);
  const auto root = ui.rootContainer(builder.view());
  auto input = [&](std::string_view name) {
    const auto c = control(root, ComponentType::Input,
        (name == "Attribute name" || name == "Default attribute value")
            ? app_ui::AddCharacterAttribute : 0, name);
    return InputId{c.index, c.generation};
  };
  auto dispatch = [&](SDL_Event event) {
    const bool consumed = ui.processEvent(event);
    for (const auto &action : ui.drainEvents())
      builder.action(action);
    builder.pointer(event, consumed);
    ui.update();
  };
  auto drag = [&](float x, float y, float tx, float ty) {
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = x;
    event.button.y = y;
    dispatch(event);
    SDL_Event motion{};
    motion.type = SDL_EVENT_MOUSE_MOTION;
    motion.motion.x = tx;
    motion.motion.y = ty;
    motion.motion.xrel = tx - x;
    motion.motion.yrel = ty - y;
    dispatch(motion);
    event.type = SDL_EVENT_MOUSE_BUTTON_UP;
    event.button.x = tx;
    event.button.y = ty;
    dispatch(event);
  };
  ASSERT_EQ(builder.draft().fields.size(), 2);
  EXPECT_FALSE(ui.input(input("Sheet name")));
  act(app_ui::AddCharacterText);
  auto paper = ui.container(builder.viewer().tabletopElement())->outer;
  drag(paper.x + paper.w * .2f, paper.y + paper.h * .25f,
       paper.x + paper.w * .6f, paper.y + paper.h * .35f);
  ASSERT_EQ(builder.draft().fields.size(), 3);
  EXPECT_NEAR(builder.draft().fields[2].x, .2, .001);
  EXPECT_NEAR(builder.draft().fields[2].width, .4, .001);
  auto field = builder.draft().fields[2];
  drag(paper.x + paper.w * (field.x + field.width / 2),
       paper.y + paper.h * (field.y + field.height / 2),
       paper.x + paper.w * (field.x + field.width / 2) + 24,
       paper.y + paper.h * (field.y + field.height / 2) + 16);
  EXPECT_NEAR(builder.draft().fields[2].x, field.x + 24 / paper.w, .001);
  EXPECT_NEAR(builder.draft().fields[2].y, field.y + 16 / paper.h, .001);
  field = builder.draft().fields[2];
  drag(paper.x + paper.w * (field.x + field.width) - 1,
       paper.y + paper.h * (field.y + field.height / 2),
       paper.x + paper.w * (field.x + field.width) + 19,
       paper.y + paper.h * (field.y + field.height / 2));
  EXPECT_GT(builder.draft().fields[2].width, field.width);
  act(app_ui::OpenCampaignAttributes);
  act(app_ui::OpenCreateAttribute);
  ui.setInputText(input("Attribute name"), "Strength");
  ui.setInputText(input("Default attribute value"), "10");
  act(app_ui::AddCharacterAttribute);
  ASSERT_EQ(builder.draft().fields.size(), 4);
  act(app_ui::CloseCampaignAttributes);
  // Select the independently drawn field and link it to the new attribute.
  field = builder.draft().fields[2];
  const float fx = paper.x + paper.w * (field.x + field.width / 2),
              fy = paper.y + paper.h * (field.y + field.height / 2);
  drag(fx, fy, fx, fy);
  const auto choiceRef =
      control(root, ComponentType::Combo, app_ui::SelectCharacterAttribute);
  const ComboId choice{choiceRef.index, choiceRef.generation};
  ASSERT_EQ(ui.combo(choice)->items.size(), 4);
  reveal(ui.combo(choice)->placement);
  auto rect = ui.element(ui.combo(choice)->placement)->rect;
  SDL_Event event{};
  event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  event.button.button = SDL_BUTTON_LEFT;
  event.button.x = rect.x + 20;
  event.button.y = rect.y + rect.h / 2;
  dispatch(event);
  event.type = SDL_EVENT_MOUSE_BUTTON_UP;
  dispatch(event);
  event = {};
  event.type = SDL_EVENT_KEY_DOWN;
  event.key.key = SDLK_DOWN;
  for (int i = 0; i < 3; ++i) dispatch(event);
  event.key.key = SDLK_RETURN;
  dispatch(event);
  EXPECT_EQ(ui.combo(choice)->selected, 3);
  ui.setInputText(input("Field name"), "Strength");
  act(app_ui::ApplyCharacterField);
  ASSERT_EQ(builder.draft().fields[2].attribute, 3);
  act(app_ui::SaveCharacterTemplate);
  ASSERT_EQ(session.characters().sheets.size(), 1);
  const auto sheetId = session.characters().sheets[0].id;
  ASSERT_TRUE(session.assignCharacter("Alice", sheetId));
  ASSERT_TRUE(session.setCharacterValue("Alice", sheetId, field.id, "18"));
  const auto values = *vtt::findCharacter(session.characters(), "Alice");
  EXPECT_FALSE(
      builder.action({UIEventType::Click, {}, app_ui::OpenCharacterSheet}));
  EXPECT_EQ(control(root, ComponentType::Input, app_ui::EditCharacterValue)
                .generation,
            0);
  EXPECT_FALSE(button(root, app_ui::OpenCharacterSheet).valid());
  ui.setInputText(input("Default field value"), "12");
  act(app_ui::ApplyCharacterField);
  act(app_ui::OpenPdfPageDialog);
  EXPECT_TRUE(
      ui.element(ui.container(builder.viewer().tabletopElement())->placement));
  const auto pageRef =
      control(root, ComponentType::Input, app_ui::ConfirmPdfPage);
  ui.setInputText({pageRef.index, pageRef.generation}, "2");
  ASSERT_TRUE(
      builder.action({UIEventType::Submit, pageRef, app_ui::ConfirmPdfPage}));
  ASSERT_TRUE(until([&] {
    builder.poll();
    return builder.viewer().pageReady() && builder.viewer().page() == 2;
  }));
  EXPECT_EQ(control(root, ComponentType::Input, app_ui::EditCharacterValue)
                .generation,
            0);
  act(app_ui::AddCharacterCheckbox);
  paper = ui.container(builder.viewer().tabletopElement())->outer;
  drag(paper.x + paper.w * .2f, paper.y + paper.h * .2f,
       paper.x + paper.w * .26f, paper.y + paper.h * .3f);
  ASSERT_EQ(builder.draft().fields.size(), 5);
  EXPECT_EQ(builder.draft().fields[4].page, 2);
  EXPECT_EQ(builder.draft().fields[4].kind, vtt::CharacterFieldKind::Checkbox);
  ui.setInputText(input("Default field value"), "true");
  act(app_ui::ApplyCharacterField);
  act(app_ui::SaveCharacterTemplate);
  EXPECT_EQ(*vtt::findCharacter(session.characters(), "Alice"), values);
  EXPECT_EQ(session.characters().sheets[0].attributes[2].defaultValue, "12");
  EXPECT_EQ(session.characters().sheets[0].fields[4].defaultValue, "true");
  act(app_ui::CloseCharacterBuilder);
  EXPECT_EQ(ui.activeView(), views.game);
  EXPECT_EQ(ui.resource(tabletopResource)->texture, tabletopTexture);
  EXPECT_EQ(cachedPage(1), tabletopTexture);
  EXPECT_NE(gpu.renderer().textures().access(tabletopTexture).getTexture(),
            nullptr);
  vtt::CharacterSheets restored;
  std::string error;
  ASSERT_TRUE(restored.open(*session.campaign(), error)) << error;
  EXPECT_EQ(restored.data(), session.characters());
}

TEST_F(PdfLibraryTest, PlayerSheetKeepsMultipageDraftUntilExplicitSave) {
  theme.fonts["quest-sheet"] = gpu.renderer().texts().loadFont(
      "sheet-detail", std::string(PDF_TEST_SOURCE_DIR) + "/assets/AvQest.ttf", 128);
  ASSERT_NE(theme.fonts["quest-sheet"], INVALID_FONT);
  vtt::Session host;
  ASSERT_TRUE(host.newCampaign("Remote Characters", 0, root));
  const auto pdf = host.importPdf(source);
  ASSERT_TRUE(pdf);
  vtt::CharacterSheet sheet{
      0,
      "Player Sheet",
      *pdf,
      {{1, "HP", "8"}},
      {{1, 1, 1, "Hit points", vtt::CharacterFieldKind::Text, .2, .2, .4, .1},
       {2, 2, 1, "Hit points again", vtt::CharacterFieldKind::Text, .2, .2, .4,
        .1},
       {3, 2, 0, "Inspired", vtt::CharacterFieldKind::Checkbox, .3, .5, .08,
        .08}}};
  ASSERT_TRUE(host.saveCharacterSheet(sheet));
  ASSERT_TRUE(host.startServer());
  session.cancelJoin();
  ASSERT_TRUE(
      session.join("Alice", "127.0.0.1:" + std::to_string(host.port()), root));
  ASSERT_TRUE(until([&] {
    host.poll();
    return session.inCampaign() && !session.syncingAssets() &&
           vtt::findCharacter(session.characters(), "Alice");
  }));
  // Joining assigns the campaign template without changing any field values.
  ASSERT_TRUE(vtt::findCharacter(host.characters(), "Alice"));
  EXPECT_TRUE(
      vtt::findCharacter(host.characters(), "Alice")->attributes.empty());
  app_ui::CharacterSheetBuilder builder(session, ui, views, gpu);
  app_ui::CharacterSheetView reader(session, ui, views, gpu);
  ASSERT_TRUE(builder.build(theme));
  ASSERT_TRUE(reader.build(theme));
  EXPECT_NE(builder.view(), reader.view());
  EXPECT_TRUE(
      builder.action({UIEventType::Click, {}, app_ui::OpenCharacterBuilder}));
  EXPECT_FALSE(builder.active());
  EXPECT_TRUE(
      reader.action({UIEventType::Click, {}, app_ui::OpenCharacterSheet}));
  ASSERT_TRUE(reader.active());
  auto ready = [&] {
    return until([&] {
      host.poll();
      reader.poll();
      return reader.viewer().pageReady();
    });
  };
  ASSERT_TRUE(ready());
  const auto rootView = ui.rootContainer(reader.view());
  auto ref =
      control(rootView, ComponentType::Input, app_ui::EditCharacterValue);
  InputId id{ref.index, ref.generation};
  ASSERT_TRUE(ui.input(id));
  EXPECT_EQ(ui.input(id)->text, "8");
  EXPECT_TRUE(ui.input(id)->autoFit);
  EXPECT_NE(ui.input(id)->fontAtlas, INVALID_FONT_ATLAS);
  EXPECT_EQ(ui.input(id)->fontAtlas,
            gpu.renderer().texts().getAtlasId("character-sheet-fields"));
  ui.setInputText(id, "14");
  ASSERT_TRUE(
      reader.action({UIEventType::Submit, ref, app_ui::EditCharacterValue}));
  ASSERT_TRUE(
      reader.action({UIEventType::FocusLost, ref, app_ui::EditCharacterValue}));
  for (int i = 0; i < 10; ++i) {
    session.poll();
    host.poll();
    reader.poll();
  }
  EXPECT_TRUE(
      vtt::findCharacter(host.characters(), "Alice")->attributes.empty());
  // Zoom preserves exact field placement and the unsubmitted draft.
  const auto old = ui.element(ui.input(id)->placement)->rect;
  const auto paper = ui.container(reader.viewer().tabletopElement())->outer;
  SDL_Event wheel{};
  wheel.type = SDL_EVENT_MOUSE_WHEEL;
  wheel.wheel.mouse_x = old.x + old.w / 2;
  wheel.wheel.mouse_y = old.y + old.h / 2;
  wheel.wheel.y = 1;
  reader.pointer(wheel, false);
  reader.poll();
  const auto zoomed = ui.container(reader.viewer().tabletopElement())->outer;
  const auto scaled = ui.element(ui.input(id)->placement)->rect;
  EXPECT_GT(zoomed.w, paper.w);
  EXPECT_NEAR((scaled.x - zoomed.x) / zoomed.w, .2, .001);
  EXPECT_NEAR(scaled.w / zoomed.w, .4, .001);
  ASSERT_TRUE(reader.viewer().goToPage(2));
  ASSERT_TRUE(ready());
  ref = control(rootView, ComponentType::Input, app_ui::EditCharacterValue);
  id = {ref.index, ref.generation};
  EXPECT_EQ(ui.input(id)->text, "14"); // Linked draft survives changing pages.
  // Locate the checkbox through its field box on page 2.
  auto checkbox = [&](auto &&self, ContainerId parent) -> CheckboxId {
    const auto c = *ui.container(parent);
    for (size_t i = 0; i < c.innerCount; ++i) {
      const auto r = ui.element(c.innerElements[i])->component;
      if (r.type == ComponentType::Checkbox)
        return {r.index, r.generation};
      if (r.type == ComponentType::Container)
        if (auto found = self(self, {r.index, r.generation}); found.valid())
          return found;
    }
    return {};
  };
  const auto check = checkbox(checkbox, reader.viewer().tabletopElement());
  ASSERT_TRUE(check.valid());
  ui.setCheckboxChecked(check, true);
  reader.action({UIEventType::ValueChanged,
                 componentRef(ComponentType::Checkbox, check),
                 app_ui::EditCharacterValue});
  EXPECT_TRUE(vtt::findCharacter(host.characters(), "Alice")->fields.empty());
  EXPECT_TRUE(
      reader.action({UIEventType::Click, {}, app_ui::SaveCharacterValues}));
  EXPECT_TRUE(session.characterSavePending());
  ASSERT_TRUE(until([&] {
    host.poll();
    reader.poll();
    const auto p = vtt::findCharacter(host.characters(), "Alice");
    return !session.characterSavePending() && p->attributes.contains(1) &&
           p->attributes.at(1) == "14" && p->fields.at(3) == "true" &&
           session.characters() == host.characters();
  }));
  EXPECT_TRUE(session.characterSaveSucceeded());
  const auto savedState = host.characters();
  const auto metadata = host.campaign()->directory / "players.json";
  ASSERT_TRUE(std::filesystem::remove(metadata));
  ASSERT_TRUE(std::filesystem::create_directory(metadata));
  ui.setInputText(id, "21");
  reader.action({UIEventType::Submit, ref, app_ui::EditCharacterValue});
  reader.action({UIEventType::Click, {}, app_ui::SaveCharacterValues});
  ASSERT_TRUE(until([&] {
    host.poll();
    reader.poll();
    return !session.characterSavePending();
  }));
  EXPECT_FALSE(session.characterSaveSucceeded());
  EXPECT_EQ(host.characters(), savedState);
  EXPECT_EQ(ui.input(id)->text, "21"); // Failed Save retains the local draft.
  const auto saveButton = button(rootView, app_ui::SaveCharacterValues);
  EXPECT_TRUE(ui.button(saveButton)->enabled);
  ASSERT_TRUE(std::filesystem::remove(metadata));
  {
    std::ofstream output(metadata);
    output << vtt::encodePlayers(savedState);
  }
  reader.action({UIEventType::Click, {}, app_ui::SaveCharacterValues});
  ASSERT_TRUE(until([&] {
    host.poll();
    reader.poll();
    return !session.characterSavePending();
  }));
  EXPECT_TRUE(session.characterSaveSucceeded());
  EXPECT_EQ(vtt::findCharacter(host.characters(), "Alice")->attributes.at(1),
            "21");

  ui.setInputText(id, "99");
  reader.action({UIEventType::ValueChanged, ref, app_ui::EditCharacterValue});
  ASSERT_TRUE(reader.escape());
  EXPECT_EQ(vtt::findCharacter(host.characters(), "Alice")->attributes.at(1),
            "21");
  reader.action({UIEventType::Click, {}, app_ui::OpenCharacterSheet});
  ASSERT_TRUE(ready());
  ref = control(rootView, ComponentType::Input, app_ui::EditCharacterValue);
  EXPECT_EQ(ui.input({ref.index, ref.generation})->text, "21");
  session.cancelJoin();
  reader.poll();
  EXPECT_FALSE(reader.active());
  EXPECT_EQ(ui.activeView(), views.playerLogin);
}

TEST_F(PdfLibraryTest, GmOpensOnlinePlayerSheetAndSavesWithoutEditingTemplate) {
  const auto pdf = session.importPdf(source);
  ASSERT_TRUE(pdf);
  ASSERT_TRUE(session.startServer());
  vtt::Session alice;
  ASSERT_TRUE(
      alice.join("Alice", "127.0.0.1:" + std::to_string(session.port()), root));
  ASSERT_TRUE(until([&] {
    alice.poll();
    return alice.inCampaign();
  }));
  EXPECT_FALSE(vtt::findCharacter(session.characters(), "Alice"));
  vtt::CharacterSheet sheet{0,
                            "Hero",
                            *pdf,
                            {},
                            {{1, 1, 0, "Name", vtt::CharacterFieldKind::Text,
                              .2, .2, .4, .1, "New hero"}}};
  ASSERT_TRUE(session.saveCharacterSheet(
      sheet)); // Also assigns already online players.
  ASSERT_TRUE(vtt::findCharacter(session.characters(), "Alice"));
  const auto layout = session.characters().sheets;
  app_ui::refresh(ui, views, session);
  ui.update();
  ASSERT_EQ(views.rosterSheetButtons.size(), 2);
  EXPECT_TRUE(ui.button(views.rosterSheetButtons[1])->enabled);
  app_ui::CharacterSheetView reader(session, ui, views, gpu);
  ASSERT_TRUE(reader.build(theme));
  const auto rect =
      ui.element(ui.button(views.rosterSheetButtons[1])->placement)->rect;
  SDL_Event event{};
  event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  event.button.button = SDL_BUTTON_LEFT;
  event.button.x = rect.x + rect.w / 2;
  event.button.y = rect.y + rect.h / 2;
  for (auto type : {SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_EVENT_MOUSE_BUTTON_UP}) {
    event.type = type;
    ui.processEvent(event);
    for (const auto &e : ui.drainEvents())
      reader.action(e);
  }
  ASSERT_TRUE(reader.active());
  EXPECT_EQ(reader.player(), "Alice");
  ASSERT_TRUE(until([&] {
    alice.poll();
    reader.poll();
    return reader.viewer().pageReady();
  }));
  const auto ref = control(ui.rootContainer(reader.view()),
                           ComponentType::Input, app_ui::EditCharacterValue);
  const InputId input{ref.index, ref.generation};
  ASSERT_TRUE(ui.input(input));
  EXPECT_EQ(ui.input(input)->text, "New hero");
  const auto paper = ui.container(reader.viewer().tabletopElement())->outer;
  const auto save =
      button(ui.rootContainer(reader.view()), app_ui::SaveCharacterValues);
  ASSERT_TRUE(save.valid());
  const auto saveRect = ui.element(ui.button(save)->placement)->rect;
  EXPECT_GT(saveRect.y, paper.y + paper.h);
  ui.setInputText(input, "Aria");
  reader.action({UIEventType::Submit, ref, app_ui::EditCharacterValue});
  EXPECT_TRUE(
      vtt::findCharacter(session.characters(), "Alice")->fields.empty());
  reader.action({UIEventType::Click, {}, app_ui::SaveCharacterValues});
  EXPECT_EQ(vtt::findCharacter(session.characters(), "Alice")->fields.at(1),
            "Aria");
  EXPECT_EQ(session.characters().sheets, layout);
  ASSERT_TRUE(until([&] {
    alice.poll();
    return alice.characters() == session.characters();
  }));
  vtt::CharacterSheets restored;
  std::string error;
  ASSERT_TRUE(restored.open(*session.campaign(), error));
  EXPECT_EQ(restored.data(), session.characters());
  // The reusable context menu opens the same player's sheet by stable session ID.
  reader.action({UIEventType::Click, {}, app_ui::CloseCharacterSheet});
  app_ui::refresh(ui,views,session);
  ui.update();
  const auto row=ui.element(ui.button(views.rosterSheetButtons[1])->placement)->rect;
  event.type=SDL_EVENT_MOUSE_BUTTON_DOWN;
  event.button.button=SDL_BUTTON_RIGHT;
  event.button.x=row.x+20;event.button.y=row.y+row.h/2;
  ASSERT_TRUE(app_ui::rosterContextPointer(ui,views,session,event));
  const auto menu=ui.contextMenuRect();
  event.button.button=SDL_BUTTON_LEFT;
  event.button.x=menu.x+20;event.button.y=menu.y+15;
  for (auto type : {SDL_EVENT_MOUSE_BUTTON_DOWN,SDL_EVENT_MOUSE_BUTTON_UP}) {
    event.type=type;ui.processEvent(event);
    for (const auto &e : ui.drainEvents()) reader.action(e);
  }
  ASSERT_TRUE(reader.active());
  EXPECT_EQ(reader.player(),"Alice");
  reader.action({UIEventType::Click, {}, app_ui::CloseCharacterSheet});
  const auto saved=session.characters();
  ASSERT_TRUE(session.kickPlayer(alice.playerId()));
  ASSERT_TRUE(until([&] {alice.poll();return alice.connection()==vtt::Connection::Offline;}));
  EXPECT_EQ(session.characters(),saved);
  EXPECT_NE(alice.error().find("kicked"),std::string::npos);
  ASSERT_TRUE(alice.join("Alice","127.0.0.1:"+std::to_string(session.port()),root));
  ASSERT_TRUE(until([&] {alice.poll();return alice.inCampaign() && alice.characters()==saved;}));
  EXPECT_EQ(vtt::findCharacter(alice.characters(),"Alice")->fields.at(1),"Aria");
}

TEST_F(PdfLibraryTest,
       CharacterBuilderReopensSavedPdfWithoutStartingServerOrLibrary) {
  const auto pdf = session.importPdf(source);
  ASSERT_TRUE(pdf);
  ASSERT_TRUE(session.saveCharacterSheet(
      {0,
       "Saved Sheet",
       *pdf,
       {},
       {{1, 1, 0, "Dexterity", vtt::CharacterFieldKind::Text, .2, .2, .08, .04,
         "10"}}}));
  const auto campaign = session.campaign()->directory;
  // Continue requires a real port; this test never starts a listener.
  {
    std::ofstream manifest(campaign / "campaign.json");
    manifest
        << "{\"version\":1,\"name\":\"Library Test\",\"serverPort\":20912}";
  }
  session.cancelJoin();
  ASSERT_TRUE(session.continueCampaign(campaign / "campaign.json"));
  ASSERT_TRUE(session.assetFiles().empty());
  app_ui::CharacterSheetBuilder builder(session, ui, views, gpu);
  ASSERT_TRUE(builder.build(theme));
  ASSERT_TRUE(
      builder.action({UIEventType::Click, {}, app_ui::OpenCharacterBuilder}));
  ASSERT_TRUE(builder.active());
  ASSERT_EQ(builder.viewer().document(), *pdf);
  ASSERT_TRUE(until([&] {
    builder.poll();
    return builder.viewer().pageReady();
  }));
  EXPECT_TRUE(shown(builder.viewer().tabletopElement()));
  const auto paper = ui.container(builder.viewer().tabletopElement());
  ASSERT_GT(paper->innerCount, 0);
  const auto imageRef = ui.element(paper->innerElements[0])->component;
  ASSERT_EQ(imageRef.type, ComponentType::Image);
  const auto image = ui.image({imageRef.index, imageRef.generation});
  EXPECT_TRUE(ui.element(image->placement)->placement.visible);
  EXPECT_NE(ui.resource(image->resource)->texture, INVALID_TEXTURE_ID);
}
