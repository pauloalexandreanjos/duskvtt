#define SDL_MAIN_USE_CALLBACKS 1
#include "app_settings.hpp"
#include "app_ui.hpp"
#include "board.hpp"
#include "board_measurements.hpp"
#include "campaign_file_dialog.hpp"
#include "character_sheet_builder.hpp"
#include "character_sheet_view.hpp"
#include "first_launch.hpp"
#include "item_tabletop.hpp"
#include "lighting_renderer.hpp"
#include "music_player.hpp"
#include "pdf_library.hpp"
#include "pdf_document.hpp"
#include "roll_animation.hpp"
#include "roll_requests.hpp"
#include "scene_editor.hpp"
#include "sound_effect.hpp"
#include "token_tabletop.hpp"
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <SDL3_image/SDL_image.h>
#include <duskgpu/video.hpp>

#include <array>
#include <cmath>
#include <filesystem>
#include <memory>
#include <numbers>
#include <random>
#include <string_view>
#include <thread>
#include <vector>

namespace {
using namespace dusk;
using namespace dusk::ui;

std::string utf8Path(const std::filesystem::path &path) {
  const auto text = path.u8string();
  return {text.begin(), text.end()};
}

struct NetworkRuntime {
  bool ready = enet_initialize() == 0;
  ~NetworkRuntime() {
    if (ready)
      enet_deinitialize();
  }
};

struct App {
  NetworkRuntime network;
  GraphicsContext gpu;
  std::unique_ptr<VideoPlayer> welcomeVideo;
  app_audio::SoundEffect rollSound;
  bool rollSoundReady = false;
  app_audio::SoundEffect pressSound;
  bool pressSoundReady = false;
  uint64_t heardRollCount = 0;
  UIContext ui;
  app_ui::Views views;
  vtt::Session session;
  std::filesystem::path applicationDirectory;
  app_ui::CampaignFileDialog campaignPicker;
  app_ui::SceneEditor sceneEditor{session, ui, views, gpu};
  app_ui::PdfLibrary pdfLibrary{session, ui, views, gpu};
  app_ui::CharacterSheetBuilder characterBuilder{session, ui, views, gpu};
  app_ui::CharacterSheetView characterSheet{session, ui, views, gpu};
  vtt::BoardCamera camera;
  app_ui::ItemTabletop itemTabletop{session, ui, views, camera, gpu};
  app_ui::TokenTabletop tokenTabletop{session, ui, views, camera, gpu};
  app_ui::BoardMeasurements boardMeasurements{session, ui, views, camera};
  app_ui::LightingRenderer lightingRenderer;
  app_ui::MusicPlayer musicPlayer{session, ui, views, gpu};
  app_ui::RollRequests rollRequests{session, ui, views};
  FontId font = INVALID_FONT;
  FontAtlasId chatFontAtlas = INVALID_FONT_ATLAS;
  FontAtlasId rosterFontAtlas = INVALID_FONT_ATLAS;
  TextureId board = INVALID_TEXTURE_ID;
  TextureId background = INVALID_TEXTURE_ID;
  std::filesystem::path loadedBoardPath;
  uint64_t loadedAssetRevision = UINT64_MAX;
  uint32_t loadedScene = UINT32_MAX;
  double boardTileSize = 0;
  std::string boardError;
  std::array<SpriteId, vtt::AnimatedDiceSides.size()> diceSprites{};
  FontAtlasId diceResultAtlas = INVALID_FONT_ATLAS;
  struct DiceResultText {
    std::string text;
    Size size;
  };
  std::array<DiceResultText, vtt::AnimatedDiceSides.back()> diceResultTexts{};
  struct AnimatedDie {
    vtt::RollResultAnimation motion;
    SpriteState sprite;
    uint16_t result = 0;
  };
  std::vector<AnimatedDie> dice;
  std::mt19937 animationRandom{std::random_device{}()};
  uint64_t seenDieSequence = 0;
  uint64_t lastAnimationTick = 0;
  float width = 1280, height = 800;
  bool dragging = false;
  bool quitRequested = false;
  uint64_t revision = UINT64_MAX;
  std::jthread pdfSetup;

  SDL_Window *window() {
    return gpu.getDevice().getWindow(gpu.windowId()).pointer();
  }
  std::string assetPath(const std::filesystem::path &file) const {
    return utf8Path(applicationDirectory / "assets" / file);
  }
  bool init() {
    const auto *base = SDL_GetBasePath();
    if (!base) {
      SDL_Log("Could not locate the DuskVTT executable folder: %s", SDL_GetError());
      return false;
    }
    const std::string_view location = base;
    applicationDirectory = std::filesystem::path(
        std::u8string(location.begin(), location.end()));
    const auto assets = applicationDirectory / "assets";
    const auto shaders = applicationDirectory / "shaders";
    if (!network.ready || !gpu.init(1280, 800, shaders))
      return false;
    auto &renderer = gpu.renderer();
    renderer.changeWindowTitle("DuskVTT");
    SDL_SetWindowResizable(window(), true);
    SDL_SetWindowMinimumSize(window(), 900, 600);
    auto &textures = renderer.textures();
    textures.load("background", assetPath("background.jpg"));
    // Resolve textures here so sprite loading works from any working directory.
    textures.load("duskvtt-container", assetPath("vtt-container.png"));
    textures.load("duskvtt-window", assetPath("vtt-window.png"));
    textures.load("duskui-components", assetPath("vtt-components.png"));
    textures.load("duskvtt-pdf-icon", assetPath("pdf.svg"));
    textures.load("duskvtt-zoom-in", assetPath("zoom-in.svg"));
    textures.load("duskvtt-zoom-out", assetPath("zoom-out.svg"));
    textures.load("duskvtt-dust", assetPath("dust.png"));
    textures.load("duskvtt-dm", assetPath("dm.png"));
    textures.load("duskvtt-noface", assetPath("noface.png"));
    textures.load("duskvtt-musical-note", assetPath("musical-note.svg"));
    const auto sprites = assets / "sprites";
    const auto dmSprite = renderer.sprites().load(
        "dm", (sprites / "dm.json").string(), textures);
    if (dmSprite == INVALID_SPRITE_ID) {
      SDL_Log("Could not load DM sprites.");
      return false;
    }
    std::array<SpriteId, vtt::TokenSpriteSheets.size()> tokenSprites;
    for (size_t i = 0; i < tokenSprites.size(); ++i) {
      const auto name = std::string(vtt::TokenSpriteSheets[i]);
      textures.load("duskvtt-" + name, assetPath(name + ".png"));
      tokenSprites[i] = renderer.sprites().load(
          name, (sprites / (name + ".json")).string(), textures);
      if (tokenSprites[i] == INVALID_SPRITE_ID) {
        SDL_Log("Could not load %s sprites.", name.c_str());
        return false;
      }
    }
    textures.load("duskvtt-items", assetPath("items.png"));
    const auto itemSprites = renderer.sprites().load(
        "items", (sprites / "items.json").string(), textures);
    if (itemSprites == INVALID_SPRITE_ID)
      return false;
    const auto dustSprite = renderer.sprites().load(
        "dust", (sprites / "dust.json").string(), textures);
    if (dustSprite == INVALID_SPRITE_ID) {
      SDL_Log("Could not load token dust animation.");
      return false;
    }
    for (size_t i = 0; i < vtt::AnimatedDiceSides.size(); ++i) {
      const auto sides = std::to_string(vtt::AnimatedDiceSides[i]);
      textures.load("duskvtt-dice" + sides,
                    assetPath("dicerolling" + sides + ".png"));
      const auto id = renderer.sprites().load(
          "dice" + sides, (sprites / ("dice" + sides + ".json")).string(),
          textures);
      if (id == INVALID_SPRITE_ID ||
          !renderer.sprites().access(id).animation("roll")) {
        SDL_Log("Could not load D%s roll sprite.", sides.c_str());
        return false;
      }
      diceSprites[i] = id;
    }
    background = textures.getId("background");
    if (background == INVALID_TEXTURE_ID ||
        !textures.execute()) {
      SDL_Log("Could not load background or dice sprite assets.");
      return false;
    }
    auto loaded = loadUIJson(ui, assets / "ui" / "vtt.json",
                            {.renderer = &renderer,
                             .spriteDirectory = applicationDirectory});
    if (!loaded) {
      SDL_Log("Could not load UI: %s", loaded.error.c_str());
      return false;
    }
    font = loaded.document.defaultFont;
    chatFontAtlas = renderer.texts().createAtlas(
        "chat", loaded.document.fonts.at("quest-chat"));
    if (chatFontAtlas == INVALID_FONT_ATLAS) {
      SDL_Log("Could not create chat font atlas: %s", SDL_GetError());
      return false;
    }
    rosterFontAtlas = renderer.texts().createAtlas(
        "roster", loaded.document.fonts.at("quest-large"));
    if (rosterFontAtlas == INVALID_FONT_ATLAS) {
      SDL_Log("Could not create roster font atlas: %s", SDL_GetError());
      return false;
    }
    const auto resultFont = renderer.texts().loadFont(
        "dice-results", assetPath("AvQest.ttf"), 96);
    diceResultAtlas = renderer.texts().createAtlas("dice-results", resultFont);
    if (diceResultAtlas == INVALID_FONT_ATLAS) {
      SDL_Log("Could not create dice result atlas: %s", SDL_GetError());
      return false;
    }
    for (size_t i = 0; i < diceResultTexts.size(); ++i) {
      auto &result = diceResultTexts[i];
      result.text = std::to_string(i + 1);
      result.size = renderer.measureTextGlyphsFromAtlas(diceResultAtlas, result.text);
    }
    if (!app_ui::build(ui, loaded.document, views, chatFontAtlas, rosterFontAtlas))
      return false;
    for (size_t i = 0; i < vtt::DmPortraits.size(); ++i) {
      views.dmResources[i] = ui.createSpriteResource(
          renderer.sprites().access(dmSprite), vtt::DmPortraits[i]);
      if (!views.dmResources[i].valid()) return false;
    }
    if (!tokenTabletop.build(loaded.document, tokenSprites, dustSprite))
      return false;
    if (!itemTabletop.build(loaded.document, itemSprites))
      return false;
    if (!musicPlayer.build(loaded.document)) return false;
    if (!pdfLibrary.build(loaded.document)) return false;
    if (!characterBuilder.build(loaded.document)) return false;
    if (!characterSheet.build(loaded.document)) return false;
    if (!rollRequests.build(loaded.document)) return false;
    if (!sceneEditor.build(loaded.document) ||
        !lightingRenderer.init(gpu, shaders)) return false;
    int w, h;
    SDL_GetWindowSize(window(), &w, &h);
    resize(float(w), float(h));
    refresh();
    rollSoundReady = rollSound.load(assetPath("diceroll.wav").c_str());
    if (!rollSoundReady)
      SDL_Log("Could not initialize dice audio: %s", SDL_GetError());
    pressSoundReady = pressSound.load(assetPath("press.wav").c_str());
    if (!pressSoundReady)
      SDL_Log("Could not initialize button audio: %s", SDL_GetError());
    if (!tokenTabletop.loadMoveSound(assetPath("move.wav").c_str()))
      SDL_Log("Could not initialize token movement audio: %s", SDL_GetError());
    lastAnimationTick = SDL_GetTicks();
    const auto launch = app_config::recordLaunch(applicationDirectory);
    if (!launch.error.empty())
      SDL_Log("%s", launch.error.c_str());
    std::string settingsError;
    const auto settings =
        app_config::loadSettings(applicationDirectory, settingsError);
    if (!settingsError.empty())
      SDL_Log("%s", settingsError.c_str());
    ui.setInputText(views.name, settings.playerName);
    ui.setInputText(views.address, settings.playerAddress);
    ui.setInputText(views.dmName, settings.dmName);
    ui.setInputText(views.port, std::to_string(settings.dmPort));
    musicPlayer.setShowNowPlaying(settings.showNowPlaying);
    if (launch.showWelcome)
      playWelcomeVideo();
#ifdef _WIN32
    pdfSetup = std::jthread([](std::stop_token stop) {
      const auto error = vtt::preparePdfTools(stop);
      if (!error.empty() && !stop.stop_requested())
        SDL_Log("%s", error.c_str());
    });
#endif
    return true;
  }
  void playWelcomeVideo() {
    if (!welcomeVideo) {
      welcomeVideo = std::make_unique<VideoPlayer>(gpu.getDevice());
      const auto path = assetPath("welcome.mp4");
      if (!welcomeVideo->open(path)) {
        SDL_Log("Could not load welcome video: %s", path.c_str());
        welcomeVideo.reset();
        return;
      }
    }
    welcomeVideo->stop();
    welcomeVideo->play();
  }
  void refresh() {
    app_ui::refresh(
        ui, views, session,
        [&](std::string_view text) {
          return gpu.renderer().measureTextGlyphs(text);
        },
        [&](std::string_view text) {
          return gpu.renderer().measureTextGlyphsFromAtlas(chatFontAtlas, text);
        },
        [&](std::string_view text) {
          return gpu.renderer().measureTextGlyphsFromAtlas(rosterFontAtlas, text);
        });
    if (!boardError.empty())
      ui.setLabelText(views.gameError, boardError);
    revision = session.revision();
  }
  void resize(float w, float h) {
    width = w;
    height = h;
    camera.resize(w, h);
    if (board == INVALID_TEXTURE_ID)
      camera.setBoard(w, h);
    app_ui::resize(ui, views, w, h);
    rollRequests.resize();
    tokenTabletop.resize();
    itemTabletop.resize();
    musicPlayer.resize();
    sceneEditor.resize(w, h);
    characterBuilder.resize(w, h);
    characterSheet.resize(w, h);
    revision = UINT64_MAX;
  }
  void cancel() {
    boardMeasurements.reset();
    rollRequests.reset();
    musicPlayer.reset();
    tokenTabletop.reset();
    itemTabletop.reset();
    characterBuilder.reset();
    characterSheet.reset();
    pdfLibrary.reset();
    app_ui::resetDiceBar(ui, views);
    sceneEditor.reset();
    campaignPicker.cancel();
    ui.setButtonEnabled(views.continueButton, true);
    session.cancelJoin();
    app_ui::showExitModal(ui, views, false);
    ui.changeView(views.welcome);
    dragging = false;
    SDL_CaptureMouse(false);
    clearDice();
    ui.setInputText(views.chatInput, "");
    if (board != INVALID_TEXTURE_ID)
      gpu.renderer().textures().release(board);
    board = INVALID_TEXTURE_ID;
    loadedBoardPath.clear();
    loadedScene = UINT32_MAX;
    loadedAssetRevision = UINT64_MAX;
    boardTileSize = 0;
    boardError.clear();
    camera.reset();
    refresh();
  }
  void clearDice() {
    dice.clear();
    rollSound.stop();
    heardRollCount = session.rollCount();
    seenDieSequence = session.dieSequence();
  }
  void enterDmCampaign() {
    boardMeasurements.reset();
    rollRequests.reset();
    musicPlayer.reset();
    tokenTabletop.reset();
    itemTabletop.reset();
    characterBuilder.reset();
    characterSheet.reset();
    pdfLibrary.reset();
    app_ui::resetDiceBar(ui, views);
    std::string settingsError;
    if (!app_config::saveDmSettings(applicationDirectory, session.name(),
                                   session.port(), settingsError))
      SDL_Log("%s", settingsError.c_str());
    ui.setInputText(views.dmName, session.name());
    sceneEditor.reset();
    loadedScene = UINT32_MAX;
    clearDice();
    dragging = false;
    camera.reset();
    ui.changeView(views.game);
    refresh();
  }
  bool requestClose() {
    tokenTabletop.cancelDrag();
    itemTabletop.cancelDrag();
    if (quitRequested || ui.activeView() != views.game)
      return true;
    dragging = false;
    SDL_CaptureMouse(false);
    pdfLibrary.closePageDialog();
    rollRequests.close();
    if (views.entityModalOpen) tokenTabletop.escape();
    if (views.itemModalOpen)
      itemTabletop.escape();
    app_ui::showExitModal(ui, views, true);
    return false;
  }
  void playButtonSound() {
    if (pressSoundReady && !pressSound.play())
      SDL_Log("Could not play button audio: %s", SDL_GetError());
  }
  bool processUiEvent(const SDL_Event &event) {
    bool buttonPress = false;
    if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
        event.button.button == SDL_BUTTON_LEFT && !ui.contextMenuOpen() &&
        !ui.resizeCursorAt(event.button.x, event.button.y)) {
      const auto *element = ui.element(ui.hitTest(event.button.x, event.button.y));
      if (element && element->component.type == ComponentType::Button) {
        const auto *button = ui.button(
            {element->component.index, element->component.generation});
        buttonPress = button && button->enabled;
      }
    }
    const bool consumed = ui.processEvent(event, window());
    if (consumed && buttonPress)
      playButtonSound();
    return consumed;
  }
  void handleActions(const SDL_Event &input) {
    const bool exiting = views.exitModalOpen;
    const bool choosingPage = views.pdfPageModalOpen;
    for (const auto &event : ui.drainEvents()) {
      if (input.type == SDL_EVENT_KEY_DOWN && event.type == UIEventType::Click &&
          event.source.type == ComponentType::Button)
        playButtonSound();
      if (views.itemModalOpen) {
        itemTabletop.action(event);
        continue;
      }
      if (views.entityModalOpen) { tokenTabletop.action(event); continue; }
      if (exiting) {
        if (event.type == UIEventType::Click && views.exitModalOpen) {
          if (event.actionId == app_ui::ConfirmExit) {
            if (views.exitIntent == app_ui::ExitIntent::EndSession) {
              if (session.mode() == vtt::Mode::DM && session.inCampaign()) {
                session.stopServer();
                cancel();
                return;
              }
              app_ui::showExitModal(ui, views, false);
            } else {
              quitRequested = true;
            }
          } else if (event.actionId == app_ui::CancelExit)
            app_ui::showExitModal(ui, views, false);
        }
        continue;
      }
      if (choosingPage) {
        pdfLibrary.action(event);
        continue;
      }
      if (!campaignPicker.pending() && event.type == UIEventType::Click &&
          event.actionId == app_ui::ToggleSceneLighting) {
        const auto *scene = session.activeScene();
        if (ui.activeView() == views.game && session.mode() == vtt::Mode::DM &&
            scene && scene->allowsTokens()) {
          const auto id = scene->id;
          auto lighting = scene->lighting;
          lighting.enabled = !lighting.enabled;
          session.setSceneLighting(id, std::move(lighting));
        }
        refresh();
        continue;
      }
      if (!campaignPicker.pending() && app_ui::sideWindowAction(ui, views, event)) {
        refresh();
        continue;
      }
      if (!campaignPicker.pending() && rollRequests.action(event)) {
        refresh();
        continue;
      }
      if (!campaignPicker.pending() && boardMeasurements.action(event)) {
        refresh();
        continue;
      }
      if (!campaignPicker.pending() && itemTabletop.action(event)) {
        refresh();
        continue;
      }
      if (!campaignPicker.pending() && tokenTabletop.action(event)) {
        refresh();
        continue;
      }
      if (!campaignPicker.pending() && musicPlayer.action(event)) {
        if (event.actionId == app_ui::ToggleNowPlaying) {
          std::string error;
          if (!app_config::saveNowPlayingVisibility(applicationDirectory,
                                                     musicPlayer.showNowPlaying(), error))
            SDL_Log("%s", error.c_str());
        }
        refresh(); continue;
      }
      if (!campaignPicker.pending() && app_ui::rosterTokenAction(ui, views, session, event)) {
        refresh();
        continue;
      }
      if (event.type == UIEventType::ContextMenuSelected &&
          event.actionId == app_ui::KickPlayer) {
        if (!campaignPicker.pending() && ui.activeView() == views.game &&
            session.mode() == vtt::Mode::DM) {
          session.kickPlayer(event.contextId);
          refresh();
        }
        continue;
      }
      if (!campaignPicker.pending() && characterSheet.action(event))
        continue;
      if (!campaignPicker.pending() && characterBuilder.action(event))
        continue;
      if (!campaignPicker.pending() && sceneEditor.action(event))
        continue;
      if (!campaignPicker.pending() && pdfLibrary.action(event))
        continue;
      if (event.type == UIEventType::ValueChanged &&
          event.actionId == app_ui::ChooseGameScene &&
          !campaignPicker.pending()) {
        const auto selected = ui.combo(views.scene)->selected;
        if (selected < views.gameSceneIds.size())
          session.selectScene(views.gameSceneIds[selected]);
        continue;
      }
      if (event.type != UIEventType::Click && event.type != UIEventType::Submit)
        continue;
      if (campaignPicker.pending())
        continue;
      if (app_ui::diceBarAction(ui, views, event))
        continue;
      switch (event.actionId) {
      case app_ui::RollSelectedDice:
        if (ui.activeView() == views.game && views.diceBarEnabled &&
            !views.diceSelection.empty()) {
          bool rolled = true;
          for (const auto &command : views.diceSelection.commands()) {
            if (!session.sendChat(command)) {
              rolled = false;
              break;
            }
          }
          if (rolled) {
            app_ui::resetDiceBar(ui, views);
            rollRequests.rolled();
          }
          refresh();
        }
        break;
      case app_ui::EndSession:
        if (session.mode() == vtt::Mode::DM && session.inCampaign() &&
            ui.activeView() == views.game) {
          dragging = false;
          SDL_CaptureMouse(false);
          app_ui::showExitModal(ui, views, true, app_ui::ExitIntent::EndSession);
          return;
        }
        break;
      case app_ui::Logout:
        if (session.mode() == vtt::Mode::Player) {
          cancel();
          return;
        }
        break;
      case app_ui::HidePlayers:
      case app_ui::ShowPlayers:
        app_ui::showGamePanel(ui, views, app_ui::GamePanel::Players,
                              event.actionId == app_ui::ShowPlayers);
        break;
      case app_ui::HideCommands:
      case app_ui::ShowCommands:
        app_ui::showGamePanel(ui, views, app_ui::GamePanel::Commands,
                              event.actionId == app_ui::ShowCommands);
        break;
      case app_ui::CloseApplication:
        quitRequested = requestClose();
        break;
      case app_ui::ChooseDM:
        ui.setLabelText(views.dmError, "");
        ui.changeView(views.dmSetup);
        break;
      case app_ui::ChoosePlayer:
        ui.setLabelText(views.loginError, "");
        ui.changeView(views.playerLogin);
        break;
      case app_ui::Cancel:
        cancel();
        break;
      case app_ui::NewCampaign: {
        const auto port = vtt::parsePort(ui.input(views.port)->text);
        if (!port) {
          ui.setLabelText(views.dmError,
                          "Enter a server port between 1 and 65535.");
          break;
        }
        if (!session.newCampaign(ui.input(views.campaignName)->text, *port, {},
                                  ui.input(views.dmName)->text)) {
          refresh();
          break;
        }
        enterDmCampaign();
        break;
      }
      case app_ui::ContinueCampaign:
        if (!vtt::parseDmName(ui.input(views.dmName)->text)) {
          ui.setLabelText(views.dmError,
                          "DM name: use up to 32 printable ASCII characters.");
          break;
        }
        ui.setLabelText(views.dmError, "");
        ui.setButtonEnabled(views.continueButton, false);
        campaignPicker.open(window());
        break;
      case app_ui::StartServer:
        session.startServer();
        refresh();
        break;
      case app_ui::StopServer:
        session.stopServer();
        refresh();
        break;
      case app_ui::Login:
        if (session.connection() != vtt::Connection::Connecting &&
            session.connection() != vtt::Connection::Synchronizing) {
          if (session.join(ui.input(views.name)->text,
                           ui.input(views.address)->text)) {
            std::string settingsError;
            if (!app_config::savePlayerSettings(applicationDirectory,
                                               ui.input(views.name)->text,
                                               ui.input(views.address)->text,
                                               settingsError))
              SDL_Log("%s", settingsError.c_str());
          }
          refresh();
        }
        break;
      case app_ui::SendChat:
        if (session.sendChat(ui.input(views.chatInput)->text))
          ui.setInputText(views.chatInput, "");
        refresh();
        break;
      case app_ui::ZoomIn:
        camera.zoomAt(1, {width / 2, height / 2});
        break;
      case app_ui::ZoomOut:
        camera.zoomAt(-1, {width / 2, height / 2});
        break;
      case app_ui::FitBoard:
        camera.reset();
        break;
      default:
        break;
      }
    }
  }
  void refreshBoard() {
    const auto *scene = session.activeScene();
    const auto id = scene ? scene->id : 0;
    std::filesystem::path path;
    if (scene && session.campaign())
      path = session.campaign()->directory / "assets" / scene->image;
    boardTileSize = scene ? scene->gridSize() : 0;
    if (loadedScene == id && loadedBoardPath == path &&
        (loadedAssetRevision == session.assetRevision() || session.syncingAssets()))
      return;
    const bool changedScene = loadedScene != id || loadedBoardPath != path;
    loadedScene = id;
    loadedBoardPath = path;
    loadedAssetRevision = session.assetRevision();
    boardError.clear();
    auto &textures = gpu.renderer().textures();
    const auto oldWidth = board == INVALID_TEXTURE_ID ? 0 : textures.access(board).getWidth();
    const auto oldHeight = board == INVALID_TEXTURE_ID ? 0 : textures.access(board).getHeight();
    if (board != INVALID_TEXTURE_ID)
      textures.release(board);
    board = INVALID_TEXTURE_ID;
    if (scene && session.campaign()) {
      std::string error;
      auto safe = vtt::checkedAssetPath(session.campaign()->directory / "assets",
                                        scene->image, false, error);
      std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> image(
          safe ? IMG_Load(reinterpret_cast<const char *>(safe->u8string().c_str()))
               : nullptr, SDL_DestroySurface);
      if (!image || image->w <= 0 || image->h <= 0 || image->w > 16384 ||
          image->h > 16384 || uint64_t(image->w) * image->h > 64 * 1024 * 1024) {
        boardError = "Could not load the selected scene image.";
      } else {
        const auto text = safe->u8string();
        textures.load("campaign-board", std::string(text.begin(), text.end()));
        const auto candidate = textures.getId("campaign-board");
        if (textures.execute() && candidate != INVALID_TEXTURE_ID)
          board = candidate;
        else {
          if (candidate != INVALID_TEXTURE_ID)
            textures.release(candidate);
          boardError = "Could not upload the selected scene image.";
        }
      }
    }
    if (board != INVALID_TEXTURE_ID) {
      const auto &texture = textures.access(board);
      tokenTabletop.setBoardSize({float(texture.getWidth()), float(texture.getHeight())});
      itemTabletop.setBoardSize(
          {float(texture.getWidth()), float(texture.getHeight())});
      boardMeasurements.setBoardSize({float(texture.getWidth()), float(texture.getHeight())});
      if (changedScene || oldWidth != texture.getWidth() || oldHeight != texture.getHeight())
        camera.setBoard(float(texture.getWidth()), float(texture.getHeight()));
    }
    if (board == INVALID_TEXTURE_ID) {
      tokenTabletop.setBoardSize({});
      itemTabletop.setBoardSize({});
      boardMeasurements.setBoardSize({});
    }
    if (!scene && changedScene)
      camera.setBoard(width, height);
    if (changedScene) {
      tokenTabletop.cancelDrag();
      itemTabletop.cancelDrag();
      dragging = false;
      SDL_CaptureMouse(false);
      clearDice();
    }
    revision = UINT64_MAX;
  }
  void poll() {
    sceneEditor.poll();
    if (auto selection = campaignPicker.poll()) {
      ui.setButtonEnabled(views.continueButton, true);
      if (!selection->error.empty()) {
        SDL_Log("Campaign file picker failed: %s", selection->error.c_str());
        ui.setLabelText(views.dmError, "Could not open the campaign file picker.");
      } else if (!selection->path.empty()) {
        const auto &text = selection->path;
        const auto path =
            std::filesystem::path(std::u8string(text.begin(), text.end()));
        if (session.continueCampaign(path, ui.input(views.dmName)->text)) {
          ui.setInputText(views.campaignName, session.campaign()->name);
          ui.setInputText(views.port, std::to_string(session.port()));
          enterDmCampaign();
        } else {
          refresh();
        }
      }
    }
    const auto now = SDL_GetTicks();
    const auto elapsed = now - lastAnimationTick;
    lastAnimationTick = now;
    for (auto &die : dice) {
      die.motion.update(elapsed);
      die.sprite.update(elapsed);
    }
    std::erase_if(dice, [](const auto &die) { return !die.motion.active(); });
    session.poll();
    if (session.inCampaign())
      refreshBoard();
    if (session.connection() == vtt::Connection::Joined &&
        ui.activeView() != views.game && !characterBuilder.active() && !characterSheet.active()) {
      app_ui::resetDiceBar(ui, views);
      camera.reset();
      ui.changeView(views.game);
    } else if (session.mode() == vtt::Mode::Player &&
               session.connection() == vtt::Connection::Offline &&
               ui.activeView() == views.game) {
      dragging = false;
      ui.changeView(views.playerLogin);
    }
    if (ui.activeView() != views.game || !session.inCampaign()) {
      if (views.exitModalOpen)
        app_ui::showExitModal(ui, views, false);
      clearDice();
    } else {
      if (heardRollCount != session.rollCount()) {
        heardRollCount = session.rollCount();
        if (rollSoundReady && !rollSound.play())
          SDL_Log("Could not play dice audio: %s", SDL_GetError());
      }
      for (const auto &roll : session.recentDice()) {
        if (roll.sequence <= seenDieSequence)
          continue;
        seenDieSequence = roll.sequence;
        const auto index = vtt::animatedDiceIndex(roll.sides);
        if (!index)
          continue;
        const auto &sprite = gpu.renderer().sprites().access(diceSprites[*index]);
        const auto *animation = sprite.animation("roll");
        const auto *firstFrame = sprite.frame(animation->frames.front());
        const uint64_t duration =
            animation->frames.size() * uint64_t(animation->frameDurationMs);
        const auto boardSize = board == INVALID_TEXTURE_ID
            ? vtt::Point{width, height}
            : vtt::Point{float(gpu.renderer().textures().access(board).getWidth()),
                         float(gpu.renderer().textures().access(board).getHeight())};
        std::uniform_real_distribution<float> direction(
            0, 2 * std::numbers::pi_v<float>);
        if (dice.size() == vtt::MaxRecentDice)
          dice.erase(dice.begin());
        AnimatedDie die{
            vtt::RollResultAnimation(
                boardSize, direction(animationRandom), duration,
                firstFrame->source.h / firstFrame->source.w, roll.value != 0),
            {}, roll.value <= diceResultTexts.size() ? roll.value : uint16_t{0}};
        if (die.sprite.play(sprite, "roll"))
          dice.push_back(std::move(die));
      }
    }
    if (revision != session.revision())
      refresh();
    tokenTabletop.update(float(elapsed) / 1000.f);
    itemTabletop.update(float(elapsed) / 1000.f);
    boardMeasurements.poll();
    ui.update(float(elapsed) / 1000.f);
    pdfLibrary.poll(float(elapsed) / 1000.f);
    characterBuilder.poll();
    characterSheet.poll();
    musicPlayer.poll();
    musicPlayer.update(float(elapsed) / 1000.f);
    rollRequests.poll(float(elapsed) / 1000.f);
  }
  void processEvent(const SDL_Event &event) {
    if (event.type == SDL_EVENT_WINDOW_RESIZED)
      resize(float(event.window.data1), float(event.window.data2));
    if (boardMeasurements.pointer(event)) {
      dragging = false;
      SDL_CaptureMouse(false);
      return;
    }
    if (views.itemModalOpen) {
      if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE)
        itemTabletop.escape();
      else {
        processUiEvent(event);
        handleActions(event);
      }
      dragging = false;
      SDL_CaptureMouse(false);
      return;
    }
    if (views.entityModalOpen) {
      if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE)
        tokenTabletop.escape();
      else { processUiEvent(event); handleActions(event); }
      dragging = false; SDL_CaptureMouse(false); return;
    }
    if (views.exitModalOpen && event.type == SDL_EVENT_KEY_DOWN &&
        event.key.key == SDLK_ESCAPE) {
      app_ui::showExitModal(ui, views, false);
      return;
    }
    if (welcomeVideo && event.type == SDL_EVENT_KEY_DOWN &&
        event.key.key == SDLK_ESCAPE) {
      welcomeVideo.reset();
      return;
    }
    if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
        event.key.key == SDLK_R && ui.activeView() == views.welcome) {
      playWelcomeVideo();
      return;
    }
    // The movie covers the welcome controls; do not activate them underneath
    // it.
    if (welcomeVideo)
      return;
    if (ui.contextMenuOpen()) {
      processUiEvent(event);
      handleActions(event);
      dragging = false;
      SDL_CaptureMouse(false);
      return;
    }
    if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE &&
        rollRequests.isOpen()) {
      rollRequests.close();
      return;
    }
    if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE &&
        (itemTabletop.escape() || tokenTabletop.escape()))
      return;
    if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE &&
        (characterBuilder.escape() || characterSheet.escape()))
      return;
    if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE &&
        sceneEditor.escape())
      return;
    if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE &&
        pdfLibrary.escape()) return;
    if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE &&
        (ui.activeView() == views.dmSetup ||
         ui.activeView() == views.playerLogin)) {
      cancel();
      return;
    }
    if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
      dragging = false;
      SDL_CaptureMouse(false);
    }
    const bool buildingCharacter = characterBuilder.active();
    const bool fillingCharacter = characterSheet.active();
    const bool editing = sceneEditor.active();
    const bool exiting = views.exitModalOpen;
    const bool choosingPage = views.pdfPageModalOpen;
    if (!exiting && !choosingPage && !campaignPicker.pending() &&
        itemTabletop.pointer(event)) {
      dragging = false;
      return;
    }
    if (!exiting && !choosingPage && !campaignPicker.pending() && tokenTabletop.pointer(event)) {
      dragging = false;
      return;
    }
    if (!campaignPicker.pending() && musicPlayer.pointer(event)) {
      dragging = false; return;
    }
    if (!exiting && !choosingPage && !campaignPicker.pending() &&
        app_ui::rosterContextPointer(ui, views, session, event)) {
      dragging = false;
      SDL_CaptureMouse(false);
      return;
    }
    if (app_ui::diceBarPointer(ui, views, event))
      return;
    const bool consumed = processUiEvent(event);
    app_ui::layoutSideWindows(ui, views);
    handleActions(event);
    if (choosingPage || views.pdfPageModalOpen) {
      dragging = false;
      SDL_CaptureMouse(false);
      return;
    }
    if (exiting || views.exitModalOpen)
      return;
    if (fillingCharacter || characterSheet.active()) {
      dragging = false;
      characterSheet.pointer(event, consumed);
      return;
    }
    if (buildingCharacter || characterBuilder.active()) {
      dragging = false;
      characterBuilder.pointer(event, consumed);
      return;
    }
    if (editing || sceneEditor.active()) {
      sceneEditor.pointer(event, consumed);
      return;
    }
    if (ui.activeView() != views.game)
      return;
    if (pdfLibrary.pointer(event)) return;
    const auto measurementItems = boardMeasurements.menuItems(event, consumed);
    if (itemTabletop.boardPointer(event, consumed, measurementItems)) {
      dragging = false;
      return;
    }
    if (tokenTabletop.boardPointer(event, consumed, measurementItems)) {
      dragging = false;
      return;
    }
    if (boardMeasurements.boardPointer(event, consumed, measurementItems)) {
      dragging = false;
      SDL_CaptureMouse(false);
      return;
    }
    if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
        (event.button.button == SDL_BUTTON_LEFT ||
         event.button.button == SDL_BUTTON_MIDDLE) &&
        !consumed &&
        !ui.hitTest(event.button.x, event.button.y).valid()) {
      dragging = true;
      SDL_CaptureMouse(true);
    }
    if (event.type == SDL_EVENT_MOUSE_BUTTON_UP &&
        (event.button.button == SDL_BUTTON_LEFT ||
         event.button.button == SDL_BUTTON_MIDDLE)) {
      dragging = false;
      SDL_CaptureMouse(false);
    }
    if (event.type == SDL_EVENT_MOUSE_MOTION && dragging)
      camera.pan({event.motion.xrel, event.motion.yrel});
    if (event.type == SDL_EVENT_MOUSE_WHEEL && !consumed &&
        !ui.hitTest(event.wheel.mouse_x, event.wheel.mouse_y).valid()) {
      const float direction =
          event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.f : 1.f;
      camera.zoomAt(direction * event.wheel.y,
                    {event.wheel.mouse_x, event.wheel.mouse_y});
    }
  }
  bool prepareLighting(Renderer &renderer, Frame &frame) {
    lightingRenderer.reset();
    if (sceneEditor.active()) return sceneEditor.prepareLighting(renderer, frame, lightingRenderer);
    const auto *scene = session.activeScene();
    if (ui.activeView() != views.game || board == INVALID_TEXTURE_ID ||
        !scene || !scene->allowsTokens() || !scene->lighting.enabled) return true;
    const auto lights = tokenTabletop.lightSources();
    return lightingRenderer.prepare(renderer, frame, camera, {width, height}, *scene, lights);
  }
  void drawLighting(Frame &frame, Target &target) {
    if (sceneEditor.active()) return;
    const auto bounds = camera.bounds();
    const float sx = target.width() / width, sy = target.height() / height;
    const float left = std::max(0.f, bounds.x * sx), top = std::max(0.f, bounds.y * sy);
    lightingRenderer.draw(frame, target, {left, top,
        std::min(float(target.width()), (bounds.x + bounds.width) * sx) - left,
        std::min(float(target.height()), (bounds.y + bounds.height) * sy) - top});
  }
  void drawBackground(Renderer &renderer, Target &target) {
    const auto &texture = renderer.textures().access(background);
    const float imageWidth = float(texture.getWidth()),
                imageHeight = float(texture.getHeight());
    const float scale = std::max(float(target.width()) / imageWidth,
                                 float(target.height()) / imageHeight);
    const float sourceWidth = float(target.width()) / scale,
                sourceHeight = float(target.height()) / scale;
    renderer.drawTexture(target, texture,
                         {(imageWidth - sourceWidth) / 2,
                          (imageHeight - sourceHeight) / 2, sourceWidth,
                          sourceHeight},
                         {0, 0, float(target.width()), float(target.height())});
  }
  void drawBoard(Renderer &renderer, Target &target) {
    if (ui.activeView() != views.game || board == INVALID_TEXTURE_ID)
      return;
    const auto &texture = renderer.textures().access(board);
    const auto bounds = camera.bounds();
    const float sx = float(target.width()) / width,
                sy = float(target.height()) / height;
    // Approximate a blurred black rectangle with nested alpha layers. The
    // Gaussian edge profile stays soft at any scene resolution or camera zoom.
    float previousOpacity = 0;
    for (int layer = 0; layer <= 48; ++layer) {
      const float spread = 24.f - layer;
      const float opacity = .65f * .5f * std::erfc(spread / (8.f * std::sqrt(2.f)));
      const float alpha = (opacity - previousOpacity) / (1 - previousOpacity);
      previousOpacity = opacity;
      renderer.drawRect(target,
                         {(bounds.x + 8 - spread) * sx,
                          (bounds.y + 12 - spread) * sy,
                          (bounds.width + 2 * spread) * sx,
                          (bounds.height + 2 * spread) * sy},
                         Color(0, 0, 0, alpha));
    }
    renderer.drawTexture(
        target, texture,
        {0, 0, float(texture.getWidth()), float(texture.getHeight())},
        {bounds.x * sx, bounds.y * sy, bounds.width * sx, bounds.height * sy});
    const auto lines = vtt::squareGrid(bounds, {0, 0, width, height},
                                        camera.scale(), boardTileSize);
    const Color grid(1, 1, 1, .22f);
    const float top = std::max(0.f, bounds.y),
                bottom = std::min(height, bounds.y + bounds.height),
                left = std::max(0.f, bounds.x),
                right = std::min(width, bounds.x + bounds.width);
    for (const auto x : lines.vertical)
      renderer.drawRect(target, {x * sx, top * sy, std::max(1.f, sx),
                                 (bottom - top) * sy}, grid);
    for (const auto y : lines.horizontal)
      renderer.drawRect(target, {left * sx, y * sy, (right - left) * sx,
                                 std::max(1.f, sy)}, grid);
  }

  void drawDice(Renderer &renderer, Frame &frame, Target &target) {
    if (ui.activeView() != views.game || dice.empty())
      return;
    const float sx = float(target.width()) / width,
                sy = float(target.height()) / height;
    for (const auto &die : dice) {
      const auto &sprite = renderer.sprites().access(die.sprite.spriteId());
      const auto bounds = die.motion.screenBounds(camera);
      renderer.drawSprite(target, sprite, die.sprite,
                          {bounds.x * sx, bounds.y * sy,
                           bounds.width * sx, bounds.height * sy});
    }
    // Results share the sprite's fixed screen size and board-anchored position.
    for (const auto &die : dice) {
      const auto opacity = die.motion.resultOpacity();
      if (!die.result || opacity <= 0)
        continue;
      const auto bounds = die.motion.screenBounds(camera);
      const auto &result = diceResultTexts[die.result - 1];
      if (result.size.w <= 0 || result.size.h <= 0)
        continue;
      const float w = bounds.width * sx, h = bounds.height * sy;
      const float scale = std::min(w / result.size.w, h / result.size.h);
      const float x = bounds.x * sx + (w - result.size.w * scale) / 2,
                  y = bounds.y * sy + (h - result.size.h * scale) / 2;
      const Rect destination{x, y, result.size.w * scale, result.size.h * scale};
      const float outline = std::max(1.f, 2.f * std::min(sx, sy));
      for (const auto offset : {vtt::Point{-outline, 0}, vtt::Point{outline, 0},
                                vtt::Point{0, -outline}, vtt::Point{0, outline}})
        renderer.drawTextGlyphsFromAtlas(frame, target, diceResultAtlas, result.text,
                                         {x + offset.x, y + offset.y, destination.w,
                                          destination.h}, Color(0, 0, 0, opacity));
      renderer.drawTextGlyphsFromAtlas(frame, target, diceResultAtlas, result.text,
                                       destination, Color(1, .82f, .35f, opacity));
    }
  }
};
} // namespace

SDL_AppResult SDL_AppInit(void **state, int, char **) {
  auto app = std::make_unique<App>();
  if (!app->init())
    return SDL_APP_FAILURE;
  *state = app.release();
  return SDL_APP_CONTINUE;
}
SDL_AppResult SDL_AppEvent(void *state, SDL_Event *event) {
  auto &app = *static_cast<App *>(state);
  if (event->type == SDL_EVENT_QUIT ||
      (event->type == SDL_EVENT_WINDOW_CLOSE_REQUESTED &&
       event->window.windowID == SDL_GetWindowID(app.window())))
    return app.requestClose() ? SDL_APP_SUCCESS : SDL_APP_CONTINUE;
  app.processEvent(*event);
  return app.quitRequested ? SDL_APP_SUCCESS : SDL_APP_CONTINUE;
}
SDL_AppResult SDL_AppIterate(void *state) {
  auto &app = *static_cast<App *>(state);
  if (app.quitRequested)
    return SDL_APP_SUCCESS;
  app.poll();
  auto &renderer = app.gpu.renderer();
  app.ui.update();
  app.ui.prepareStaticText(
      renderer, app.gpu.getDevice().getWindow(app.gpu.windowId()), app.font);
  auto frame = renderer.begin();
  if (!frame)
    return SDL_APP_CONTINUE;
  // Video uploads use a copy pass, which must precede the window's render pass.
  if (app.welcomeVideo) {
    if (!app.welcomeVideo->update(*frame)) {
      SDL_Log("Welcome video frame upload failed: %s", SDL_GetError());
      app.welcomeVideo.reset();
    } else if (app.welcomeVideo->isFinished()) {
      app.welcomeVideo.reset();
    }
  }
  auto &target = frame->getSwapchainTarget();
  if (!app.prepareLighting(renderer, *frame)) {
    SDL_Log("Could not render scene lighting: %s", SDL_GetError());
    return SDL_APP_FAILURE;
  }
  target.clear().color(Color(0, 0, 0, 1)).beginPass();
  if (app.welcomeVideo) {
    app.welcomeVideo->draw(
        renderer, target, {0, 0, float(target.width()), float(target.height())},
        VideoScale::Cover);
  } else {
    app.drawBackground(renderer, target);
    app.drawBoard(renderer, target);
    app.tokenTabletop.draw(renderer, target);
    app.itemTabletop.draw(renderer, target);
    app.drawLighting(*frame, target);
    app.tokenTabletop.drawEntityLabels(renderer, *frame, target);
    app.boardMeasurements.draw(renderer, *frame, target);
    app.drawDice(renderer, *frame, target);
    app.sceneEditor.draw(renderer, target);
    app.sceneEditor.drawLighting(*frame, target, app.lightingRenderer);
    app.ui.buildRenderCommands();
    app.ui.submitRenderCommands(renderer, *frame, target, renderer.textures());
    app.tokenTabletop.drawDrag(renderer, target);
    app.itemTabletop.drawDrag(renderer, target);
    app.tokenTabletop.drawDistances(renderer, *frame, target);
    app.rollRequests.draw(renderer, *frame, target, app.diceResultAtlas);
  }
  target.endPass();
  return renderer.render(*frame) ? SDL_APP_CONTINUE : SDL_APP_FAILURE;
}
void SDL_AppQuit(void *state, SDL_AppResult) {
  delete static_cast<App *>(state);
}
