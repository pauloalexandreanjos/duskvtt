#include "music_fixture.hpp"
#include "music_player.hpp"
#include <fstream>
#include <gtest/gtest.h>
#include <thread>

namespace fs = std::filesystem;
using namespace vtt;
class MusicTest : public testing::Test {
protected:
  fs::path root, source;
  void SetUp() override {
    ASSERT_EQ(enet_initialize(), 0);
    root = fs::temp_directory_path() /
           ("duskvtt-music-" +
            std::to_string(
                std::chrono::steady_clock::now().time_since_epoch().count()));
    ASSERT_TRUE(fs::create_directory(root));
    source = root / "Forest ambience.wav";
    writeMusicFixture(source);
  }
  void TearDown() override {
    std::error_code ec;
    fs::remove_all(root, ec);
    enet_deinitialize();
  }
  template <class Done>
  bool until(std::initializer_list<Session *> sessions, Done done) {
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(5);
    do {
      for (const auto session : sessions)
        session->poll();
      if (done())
        return true;
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    } while (std::chrono::steady_clock::now() < deadline);
    return false;
  }
};
TEST_F(MusicTest, ImportsValidateAudioDedupePreserveNamesAndNeverOverwrite) {
  Session dm;
  ASSERT_TRUE(dm.newCampaign("Music", 0, root));
  std::string error;
  auto duration = inspectMusic(source, error);
  ASSERT_TRUE(duration) << error;
  EXPECT_NEAR(*duration, 4, .01);
  const auto track = dm.importMusic(source);
  ASSERT_TRUE(track) << dm.error();
  EXPECT_EQ(*track, "music/Forest ambience.wav");
  ASSERT_EQ(dm.musicTracks().size(), 1);
  EXPECT_EQ(dm.musicTracks()[0].name, "Forest ambience");
  EXPECT_EQ(dm.importMusic(source), track);
  ASSERT_EQ(dm.musicTracks().size(), 1);
  ASSERT_TRUE(fs::create_directory(root / "other"));
  writeMusicFixture(root / "other" / source.filename(), 2, 1);
  const auto collision = dm.importMusic(root / "other" / source.filename());
  ASSERT_TRUE(collision);
  EXPECT_NE(*collision, *track);
  EXPECT_NEAR(
      *inspectMusic(dm.campaign()->directory / "assets" / *track, error), 4,
      .01);
  std::ofstream(root / "broken.mp3") << "not audio";
  EXPECT_FALSE(dm.importMusic(root / "broken.mp3"));
  fs::create_symlink(source, root / "linked.wav");
  EXPECT_FALSE(dm.importMusic(root / "linked.wav"));
  EXPECT_FALSE(dm.importMusic(root));
  std::ofstream(root / "huge.wav").put('x');
  fs::resize_file(root / "huge.wav", MaxAssetBytes + 1);
  EXPECT_FALSE(dm.importMusic(root / "huge.wav"));
  ASSERT_EQ(dm.musicTracks().size(), 2);
  EXPECT_TRUE(isMusicAsset("music/song.MP3"));
  EXPECT_TRUE(isMusicAsset("music/song.flac"));
  EXPECT_FALSE(isMusicAsset("library/song.mp3"));
  EXPECT_FALSE(isMusicAsset("music/../song.wav"));
  EXPECT_FALSE(isMusicAsset("music/song.pdf"));
  // The playlist is recovered from campaign assets, with no source files
  // needed once import has finished.
  fs::remove(source);
  const auto catalog = scanCampaignAssets(*dm.campaign(), error);
  ASSERT_TRUE(catalog);
  EXPECT_EQ(campaignMusic(*dm.campaign(), catalog->files).size(), 2);
  Session none;
  EXPECT_FALSE(none.importMusic(root / "other" / "Forest ambience.wav"));
}
TEST(MusicProtocol,
     RoundTripsAndRejectsUnsafePathsStatesDurationsAndTruncatedData) {
  net::EventParser parser;
  MusicState state{7, "music/Forest.wav", MusicPlayback::Playing, 1.25, 4, .5};
  auto packet = parser.serialize(state);
  ASSERT_TRUE(packet);
  const auto decoded = parser.parse<MusicState>(*packet);
  ASSERT_TRUE(decoded);
  EXPECT_EQ(decoded->track, state.track);
  EXPECT_EQ(decoded->playback, state.playback);
  EXPECT_DOUBLE_EQ(decoded->position, 1.25);
  EXPECT_DOUBLE_EQ(decoded->duration, 4);
  EXPECT_DOUBLE_EQ(decoded->volume, .5);
  for (size_t size = 0; size < packet->size() - net::Packet::headerSize;
       ++size) {
    net::Packet truncated(net::EventType::VTT_MUSIC);
    ASSERT_TRUE(truncated.writeBytes(
        packet->bytes().subspan(net::Packet::headerSize, size)));
    EXPECT_FALSE(parser.parse<MusicState>(truncated));
  }
  ASSERT_TRUE(packet->writeU8(0));
  EXPECT_FALSE(parser.parse<MusicState>(*packet));
  for (const auto invalid : std::vector<MusicState>{
           {0},
           {1, "../outside.wav", MusicPlayback::Playing, 0, 4, 1},
           {1, "music/song.wav", MusicPlayback(255), 0, 4, 1},
           {1, "music/song.wav", MusicPlayback::Playing, NAN, 4, 1},
           {1, "music/song.wav", MusicPlayback::Playing, 0, INFINITY, 1},
           {1, "music/song.wav", MusicPlayback::Playing, 5, 4, 1},
           {1, "music/song.wav", MusicPlayback::Playing, -1, 4, 1},
           {1, "music/song.wav", MusicPlayback::Playing, 0, 4, 1.1},
           {1, "music/song.wav", MusicPlayback::Stopped, 1, 4, 1},
           {1, "", MusicPlayback::Playing, 0, 0, 1}})
    EXPECT_FALSE(parser.serialize(invalid));
  EXPECT_TRUE(parser.serialize(MusicState{}));
}
TEST_F(MusicTest, GmTransportSyncsToPlayersAndLateJoinersAndImportsLiveAssets) {
  Session dm, alice, bob;
  ASSERT_TRUE(dm.newCampaign("Music", 0, root));
  const auto first = dm.importMusic(source);
  ASSERT_TRUE(first);
  ASSERT_TRUE(dm.playMusic(*first));
  ASSERT_TRUE(dm.startServer());
  const auto address = "127.0.0.1:" + std::to_string(dm.port());
  ASSERT_TRUE(alice.join("Alice", address, root));
  ASSERT_TRUE(until({&dm, &alice}, [&] {
    return alice.inCampaign() && alice.music().track == *first;
  }));
  EXPECT_EQ(alice.music().playback, MusicPlayback::Playing);
  EXPECT_NEAR(alice.musicPosition(), dm.musicPosition(), .2);
  EXPECT_TRUE(
      fs::is_regular_file(alice.campaign()->directory / "assets" / *first));
  EXPECT_FALSE(alice.playMusic(*first));
  EXPECT_FALSE(alice.pauseMusic());
  EXPECT_FALSE(alice.stopMusic());
  EXPECT_FALSE(alice.seekMusic(2));
  EXPECT_FALSE(alice.setMusicVolume(.2));
  EXPECT_FALSE(alice.nextMusic());
  EXPECT_FALSE(alice.importMusic(source));
  ASSERT_TRUE(dm.seekMusic(1.5));
  ASSERT_TRUE(dm.pauseMusic());
  ASSERT_TRUE(dm.setMusicVolume(.4));
  ASSERT_TRUE(until({&dm, &alice}, [&] {
    return alice.music().revision == dm.music().revision;
  }));
  EXPECT_EQ(alice.music().playback, MusicPlayback::Paused);
  EXPECT_NEAR(alice.musicPosition(), 1.5, .1);
  EXPECT_DOUBLE_EQ(alice.music().volume, .4);
  const auto paused = alice.musicPosition();
  ASSERT_TRUE(
      until({&dm, &alice}, [&] { return dm.musicPosition() == paused; }));
  writeMusicFixture(root / "Tavern.wav", 3, 1);
  const auto second = dm.importMusic(root / "Tavern.wav");
  ASSERT_TRUE(second);
  ASSERT_TRUE(dm.playMusic(*second));
  ASSERT_TRUE(until({&dm, &alice}, [&] {
    return !alice.syncingAssets() && alice.music().track == *second &&
           fs::is_regular_file(alice.campaign()->directory / "assets" /
                               *second);
  }));
  ASSERT_TRUE(bob.join("Bob", address, root));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] { return bob.inCampaign(); }));
  EXPECT_EQ(bob.music().track, *second);
  EXPECT_EQ(bob.music().playback, MusicPlayback::Playing);
  EXPECT_NEAR(bob.musicPosition(), dm.musicPosition(), .2);
  ASSERT_TRUE(dm.stopMusic());
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return alice.music().playback == MusicPlayback::Stopped &&
           bob.music().playback == MusicPlayback::Stopped;
  }));
  EXPECT_EQ(alice.musicPosition(), 0);
  ASSERT_TRUE(dm.playMusic());
  ASSERT_TRUE(dm.seekMusic(dm.music().duration));
  ASSERT_TRUE(until({&dm, &alice, &bob}, [&] {
    return dm.music().playback == MusicPlayback::Stopped;
  }));
  ASSERT_TRUE(dm.nextMusic(-1));
  EXPECT_EQ(dm.music().track, *first);
  ASSERT_TRUE(dm.seekMusic(dm.music().duration));
  ASSERT_TRUE(
      until({&dm, &alice, &bob}, [&] { return dm.music().track == *second; }));
  alice.cancelJoin();
  EXPECT_TRUE(alice.music().track.empty());
  EXPECT_EQ(alice.musicPosition(), 0);
}
TEST_F(MusicTest, DecoderPlaysPausesSeeksRecoversAndStopsOnDummyAudioDevice) {
  ASSERT_TRUE(SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy"));
  app_audio::MusicAudio audio;
  audio.apply(source, .5, true, .5f);
  ASSERT_TRUE(
      until({}, [&] { return audio.ready() || !audio.error().empty(); }));
  EXPECT_TRUE(audio.ready()) << audio.error();
  EXPECT_TRUE(audio.error().empty());
  audio.apply(source, 1.5, false, 0);
  ASSERT_TRUE(
      until({}, [&] { return audio.ready() || !audio.error().empty(); }));
  EXPECT_TRUE(audio.ready()) << audio.error();
  for (int i = 0; i < 50; ++i)
    audio.apply(source, double(i % 3), true, .2f);
  ASSERT_TRUE(
      until({}, [&] { return audio.ready() || !audio.error().empty(); }));
  EXPECT_TRUE(audio.ready()) << audio.error();
  audio.apply(root / "missing.wav", 0, true, 1);
  ASSERT_TRUE(until({}, [&] { return !audio.error().empty(); }));
  EXPECT_FALSE(audio.ready());
  audio.apply(source, 0, true, 1);
  ASSERT_TRUE(until({}, [&] { return audio.ready(); })) << audio.error();
  audio.stop();
  EXPECT_FALSE(audio.ready());
}

TEST_F(MusicTest,
       MountedAndSidebarPlayersPreservePlaybackAndWindowState) {
  using namespace dusk;
  using namespace dusk::ui;
  ASSERT_TRUE(SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy"));
  GraphicsContext gpu;
  const auto assets = fs::path(PDF_TEST_SOURCE_DIR) / "assets";
  if (!gpu.init(64, 64,
                assets.parent_path() /
                    "external/duskui/external/duskgpu/shaders"))
    GTEST_SKIP() << SDL_GetError();
  auto &renderer = gpu.renderer();
  for (const auto &[name, file] :
       std::initializer_list<std::pair<const char *, const char *>>{
           {"duskui-components", "vtt-components.png"},
           {"duskvtt-container", "vtt-container.png"},
           {"duskvtt-window", "vtt-window.png"},
           {"duskvtt-pdf-icon", "pdf.svg"},
           {"duskvtt-zoom-in", "zoom-in.svg"},
           {"duskvtt-zoom-out", "zoom-out.svg"},
           {"duskvtt-noface", "noface.png"},
           {"duskvtt-musical-note", "musical-note.svg"}})
    renderer.textures().load(name, (assets / file).string());
  for (const auto sides : AnimatedDiceSides)
    renderer.textures().load("duskvtt-dice" + std::to_string(sides),
                            (assets / ("dicerolling" + std::to_string(sides) + ".png")).string());
  ASSERT_TRUE(renderer.textures().execute());
  const auto font =
      renderer.texts().loadFont("music", (assets / "AvQest.ttf").string(), 16);
  ASSERT_TRUE(renderer.texts().createAtlas(font));
  UIContext ui;
  app_ui::Views views;
  views.game = ui.createView("Game");
  views.gameWorkspace = ui.createContainer(1280, 800);
  ASSERT_TRUE(ui.addInnerContainer(ui.rootContainer(views.game),
                                   views.gameWorkspace, {0, 0, 1280, 800}));
  const auto mount = ui.createContainer(800, 600);
  ASSERT_TRUE(
      ui.addInnerContainer(views.gameWorkspace, mount, {0, 0, 800, 600}));
  const auto large =
      renderer.texts().loadFont("roster", (assets / "AvQest.ttf").string(), 22);
  views.rosterFontAtlas = renderer.texts().createAtlas("roster", large);
  ASSERT_NE(views.rosterFontAtlas, INVALID_FONT_ATLAS);
  auto loaded = loadUIJson(ui, assets / "ui/vtt.json",
                           {.renderer = &renderer, .spriteDirectory = assets.parent_path()});
  ASSERT_TRUE(loaded) << loaded.error;
  const auto &theme = loaded.document;
  ui.setViewport(1280, 800);
  ASSERT_TRUE(ui.changeView(views.game));
  Session dm;
  ASSERT_TRUE(dm.newCampaign("Music", 0, root));
  app_ui::MusicPlayer player(dm, ui, views, gpu);
  ASSERT_TRUE(player.build(theme, mount));
  // Opening immediately after campaign creation must initialize its campaign
  // before toggling, so the first click is not lost to a reset.
  ASSERT_TRUE(player.action({UIEventType::Click, {}, app_ui::ToggleMusic}));
  EXPECT_TRUE(
      ui.element(ui.container(player.panel())->placement)->placement.visible);
  EXPECT_EQ(ui.element(ui.container(player.panel())->placement)->parent, mount);
  const auto control = [&](uint32_t action) {
    const auto *panel = ui.container(player.panel());
    for (size_t i = 0; i < panel->innerCount; ++i) {
      const auto ref = ui.element(panel->innerElements[i])->component;
      if (ref.type == ComponentType::Button) {
        const ButtonId id{ref.index, ref.generation};
        if (ui.button(id)->actionId == action)
          return id;
      }
    }
    return ButtonId{};
  };
  for (const auto &[action, icon] :
       std::initializer_list<std::pair<uint32_t, const char *>>{
           {app_ui::PreviousMusic, "previous"}, {app_ui::PlayPauseMusic, "play"},
           {app_ui::StopMusic, "stop"}, {app_ui::NextMusic, "next"},
           {app_ui::MuteMusic, "volume"}}) {
    const auto id = control(action);
    ASSERT_TRUE(id.valid());
    EXPECT_EQ(ui.button(id)->icon, theme.resources.at(icon));
    EXPECT_EQ(ui.button(id)->style, theme.styles.at("button").at("music-control"));
  }
  EXPECT_EQ(ui.button(player.nowPlayingToggle())->icon, theme.resources.at("music-note"));
  const auto *skin = ui.style(ui.button(player.playButton())->style);
  ASSERT_TRUE(skin->hoverHSV);
  ASSERT_TRUE(skin->pressedHSV);
  ASSERT_TRUE(skin->disabledHSV);
  EXPECT_FLOAT_EQ(skin->hoverHSV->hueShift, 15);
  EXPECT_FLOAT_EQ(skin->pressedHSV->brightness, 1.5f);
  EXPECT_FLOAT_EQ(skin->disabledHSV->saturation, 0);
  const auto rendersControlState = [&](const Rect &rect, float hue, float saturation,
                                       float brightness) {
    ui.buildRenderCommands();
    return std::any_of(ui.commands().begin(), ui.commands().end(), [&](const auto &command) {
      return command.type == CommandType::DrawNineSlice && command.rect.x == rect.x &&
             command.rect.y == rect.y && command.hsv && command.hsv->hueShift == hue &&
             command.hsv->saturation == saturation && command.hsv->brightness == brightness;
    });
  };
  ui.update();
  EXPECT_TRUE(rendersControlState(ui.element(ui.button(player.playButton())->placement)->rect,
                                 0, 0, 1));
  for (unsigned i = 0; i < 8; ++i) {
    const auto file = root / (std::to_string(i) +
        (i == 7 ? " Forest ambience with a long unabridged track name for the party.wav"
                : " Forest.wav"));
    writeMusicFixture(file, 4, uint16_t(i));
    ASSERT_TRUE(player.importFile(file));
  }
  ui.update();
  ASSERT_EQ(player.trackButtons().size(), 8);
  EXPECT_GT(ui.container(player.playlist())->scrollMaxY, 0);
  const auto original =
      ui.element(ui.button(player.playButton())->placement)->rect;
  SDL_Event hover{};
  hover.type = SDL_EVENT_MOUSE_MOTION;
  hover.motion.x = original.x + original.w / 2;
  hover.motion.y = original.y + original.h / 2;
  ui.processEvent(hover);
  EXPECT_TRUE(rendersControlState(original, 15, 1, 1));
  SDL_Event press{};
  press.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  press.button.button = SDL_BUTTON_LEFT;
  press.button.x = hover.motion.x;
  press.button.y = hover.motion.y;
  ui.processEvent(press);
  EXPECT_TRUE(rendersControlState(original, 0, 1, 1.5f));
  press.type = SDL_EVENT_MOUSE_BUTTON_UP;
  ui.processEvent(press);
  ui.drainEvents();
  const auto list = ui.container(player.playlist())->outer;
  SDL_Event motion{};
  motion.type = SDL_EVENT_MOUSE_MOTION;
  motion.motion.x = list.x + 100;
  motion.motion.y = list.y + 50;
  ui.processEvent(motion);
  SDL_Event wheel{};
  wheel.type = SDL_EVENT_MOUSE_WHEEL;
  wheel.wheel.mouse_x = motion.motion.x;
  wheel.wheel.mouse_y = motion.motion.y;
  wheel.wheel.y = -10;
  ASSERT_TRUE(ui.processEvent(wheel));
  ui.update();
  EXPECT_GT(ui.container(player.playlist())->scrollY, 0);
  EXPECT_EQ(ui.element(ui.button(player.playButton())->placement)->rect.y,
            original.y);
  const auto last = player.trackButtons().back();
  ASSERT_TRUE(player.action({UIEventType::Click,
                             componentRef(ComponentType::Button, last),
                             app_ui::SelectMusic}));
  ASSERT_TRUE(until({&dm}, [&] {
    player.poll();
    return player.audioReady();
  }));
  EXPECT_EQ(dm.music().playback, MusicPlayback::Playing);
  EXPECT_EQ(ui.button(player.playButton())->icon, theme.resources.at("pause"));
  ASSERT_TRUE(player.action({UIEventType::Click, {}, app_ui::PlayPauseMusic}));
  EXPECT_EQ(ui.button(player.playButton())->icon, theme.resources.at("play"));
  ASSERT_TRUE(player.action({UIEventType::Click, {}, app_ui::MuteMusic}));
  EXPECT_EQ(ui.button(control(app_ui::MuteMusic))->icon, theme.resources.at("mute"));
  ASSERT_TRUE(player.action({UIEventType::Click, {}, app_ui::MuteMusic}));
  EXPECT_EQ(ui.button(control(app_ui::MuteMusic))->icon, theme.resources.at("volume"));
  ImageId trackImage, backgroundImage, fillImage;
  const auto *musicPanel = ui.container(player.panel());
  for (size_t i = 0; i < musicPanel->innerCount; ++i) {
    const auto ref = ui.element(musicPanel->innerElements[i])->component;
    if (ref.type != ComponentType::Image)
      continue;
    const ImageId image{ref.index, ref.generation};
    if (ui.image(image)->resource == theme.resources.at("music-progress-track"))
      trackImage = image;
    else if (ui.image(image)->resource == theme.resources.at("music-progress-background"))
      backgroundImage = image;
    else
      fillImage = image;
  }
  ASSERT_TRUE(trackImage.valid());
  ASSERT_TRUE(backgroundImage.valid());
  ASSERT_TRUE(fillImage.valid());
  const auto checkProgress = [&](float fraction) {
    ui.update();
    const auto track = ui.element(ui.image(trackImage)->placement)->rect;
    const auto background = ui.element(ui.image(backgroundImage)->placement)->rect;
    EXPECT_NEAR(background.x, track.x + track.w / 9, .0001f);
    EXPECT_NEAR(background.w, track.w * 7 / 9, .0001f);
    EXPECT_FLOAT_EQ(background.y, track.y + track.h / 3);
    EXPECT_FLOAT_EQ(background.h, track.h / 3);
    const auto *fill = ui.element(ui.image(fillImage)->placement);
    EXPECT_EQ(fill->placement.visible, fraction > 0);
    if (fraction <= 0)
      return;
    const auto source = ui.resource(ui.image(fillImage)->resource)->source;
    EXPECT_FLOAT_EQ(source.x, 40);
    EXPECT_FLOAT_EQ(source.y, 824);
    EXPECT_FLOAT_EQ(source.w, 96 * fraction);
    EXPECT_FLOAT_EQ(source.h, 11);
    EXPECT_NEAR(fill->rect.x, track.x + track.w / 9, .0001f);
    EXPECT_NEAR(fill->rect.w, track.w * 7 / 9 * fraction, .0001f);
    EXPECT_FLOAT_EQ(fill->rect.y, track.y + track.h / 3);
    EXPECT_FLOAT_EQ(fill->rect.h, track.h / 3);
    EXPECT_LE(fill->rect.x + fill->rect.w, track.x + track.w);
  };
  for (const auto fraction : {0.f, .25f, .75f, 1.f}) {
    ASSERT_TRUE(dm.seekMusic(dm.music().duration * fraction));
    player.poll();
    checkProgress(fraction);
  }
  ASSERT_TRUE(ui.setContainerSize(player.panel(), 520, 390));
  player.resize();
  checkProgress(1);
  const auto progressRect = ui.element(ui.image(trackImage)->placement)->rect;
  SDL_Event seek{};
  seek.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  seek.button.button = SDL_BUTTON_LEFT;
  seek.button.x = progressRect.x + progressRect.w / 2;
  seek.button.y = progressRect.y + progressRect.h / 2;
  ASSERT_TRUE(player.pointer(seek));
  EXPECT_NEAR(dm.musicPosition(), dm.music().duration / 2, .00001);
  checkProgress(.5f);
  ASSERT_TRUE(ui.setContainerSize(player.panel(), 480, 390));
  player.resize();
  ASSERT_TRUE(dm.seekMusic(0));
  ASSERT_TRUE(player.action({UIEventType::Click, {}, app_ui::PlayPauseMusic}));
  EXPECT_EQ(dm.music().playback, MusicPlayback::Playing);
  EXPECT_EQ(ui.element(ui.label(player.nowPlaying())->placement)->parent,
            player.nowPlayingViewport());
  EXPECT_EQ(ui.element(ui.container(player.nowPlayingViewport())->placement)->parent,
            views.gameWorkspace);
  EXPECT_EQ(ui.label(player.nowPlaying())->text,
            "Now playing: " + musicName(dm.music().track));
  const auto marquee = ui.label(player.nowPlaying())->placement;
  const auto viewport = player.nowPlayingViewport();
  const float width = ui.container(viewport)->width;
  const float textWidth = ui.element(marquee)->placement.width;
  EXPECT_GT(textWidth, width); // Long names retain every glyph for scrolling.
  EXPECT_EQ(ui.element(ui.container(viewport)->placement)->placement.x, 46);
  EXPECT_EQ(ui.element(ui.container(viewport)->placement)->placement.y, 16);
  EXPECT_FLOAT_EQ(ui.element(marquee)->placement.x, width);
  player.update(.5f);
  const float moving = ui.element(marquee)->placement.x;
  EXPECT_LT(moving, width);
  player.poll();
  EXPECT_FLOAT_EQ(ui.element(marquee)->placement.x, moving);
  // The tail exits before the beginning re-enters from the opposite edge.
  player.update((width + textWidth) / 45.f - .51f);
  EXPECT_NEAR(ui.element(marquee)->placement.x + textWidth, .45f, .01f);
  player.update(.02f);
  EXPECT_NEAR(ui.element(marquee)->placement.x, width - .45f, .01f);
  ui.setViewport(900, 600);
  ui.setContainerSize(views.gameWorkspace, 900, 600);
  player.resize();
  EXPECT_LT(ui.container(viewport)->width, width);
  EXPECT_EQ(ui.label(player.nowPlaying())->text,
            "Now playing: " + musicName(dm.music().track));
  ASSERT_TRUE(player.action({UIEventType::Click, {}, app_ui::CloseMusic}));
  EXPECT_FALSE(
      ui.element(ui.container(player.panel())->placement)->placement.visible);
  EXPECT_TRUE(
      ui.element(ui.label(player.nowPlaying())->placement)->placement.visible);
  EXPECT_EQ(dm.music().playback, MusicPlayback::Playing);
  EXPECT_TRUE(player.showNowPlaying());
  const auto clickPlaybackText = [&](app_ui::MusicPlayer &music, Uint8 clicks = 2,
                                      Uint8 button = SDL_BUTTON_LEFT) {
    ui.update();
    const auto rect = ui.container(music.nowPlayingViewport())->outer;
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    event.button.button = button;
    event.button.clicks = clicks;
    event.button.x = rect.x + rect.w / 2;
    event.button.y = rect.y + rect.h / 2;
    return music.pointer(event);
  };
  EXPECT_FALSE(clickPlaybackText(player, 1));
  EXPECT_FALSE(clickPlaybackText(player, 2, SDL_BUTTON_RIGHT));
  EXPECT_FALSE(ui.element(ui.container(player.panel())->placement)->placement.visible);
  EXPECT_TRUE(clickPlaybackText(player));
  EXPECT_TRUE(ui.element(ui.container(player.panel())->placement)->placement.visible);
  EXPECT_TRUE(clickPlaybackText(player));
  EXPECT_TRUE(ui.element(ui.container(player.panel())->placement)->placement.visible);
  ASSERT_TRUE(player.action({UIEventType::Click, {}, app_ui::CloseMusic}));
  ASSERT_TRUE(player.action({UIEventType::Click, {}, app_ui::ToggleNowPlaying}));
  EXPECT_FALSE(player.showNowPlaying());
  EXPECT_FALSE(clickPlaybackText(player));
  EXPECT_FALSE(ui.element(ui.container(player.panel())->placement)->placement.visible);
  EXPECT_FALSE(ui.element(ui.container(viewport)->placement)->placement.visible);
  EXPECT_TRUE(ui.element(ui.button(player.nowPlayingToggle())->placement)->placement.visible);
  EXPECT_EQ(dm.music().playback, MusicPlayback::Playing);
  player.poll();
  EXPECT_FALSE(ui.element(ui.container(viewport)->placement)->placement.visible);
  ASSERT_TRUE(player.action({UIEventType::Click, {}, app_ui::ToggleNowPlaying}));
  EXPECT_TRUE(ui.element(ui.container(viewport)->placement)->placement.visible);
  EXPECT_FLOAT_EQ(ui.element(marquee)->placement.x, ui.container(viewport)->width);
  player.setShowNowPlaying(false);
  player.reset();
  EXPECT_FALSE(player.showNowPlaying());
  EXPECT_FALSE(player.audioReady());
  EXPECT_FALSE(
      ui.element(ui.label(player.nowPlaying())->placement)->placement.visible);

  app_ui::MusicPlayer sidebar(dm, ui, views, gpu);
  ASSERT_TRUE(sidebar.build(theme));
  ASSERT_TRUE(sidebar.action({UIEventType::Click, {}, app_ui::ToggleMusic}));
  sidebar.update(.25f);
  ui.update();
  const auto &state = app_ui::sideWindow(views, app_ui::SideWindow::Music);
  EXPECT_TRUE(state.opened);
  EXPECT_FALSE(state.custom);
  EXPECT_FLOAT_EQ(ui.container(sidebar.panel())->outer.x, -12);
  EXPECT_FLOAT_EQ(ui.container(sidebar.panel())->outer.y, 54);
  const auto playlist = ui.container(sidebar.playlist())->outer;
  const auto panel = ui.container(sidebar.panel())->outer;
  EXPECT_LE(playlist.x + playlist.w, panel.x + panel.w);
  EXPECT_LE(playlist.y + playlist.h, panel.y + panel.h);

  views.library = ui.createContainer(360, 300);
  ui.setHitBackground(views.library, true);
  ASSERT_TRUE(ui.addInnerContainer(views.gameWorkspace, views.library, {0, 0, 360, 300}));
  ASSERT_TRUE(app_ui::registerSideWindow(ui, views, theme, app_ui::SideWindow::Library,
                                        views.library));
  app_ui::showGamePanel(ui, views, app_ui::GamePanel::Library, true);
  sidebar.poll();
  EXPECT_FALSE(state.opened);
  EXPECT_FALSE(ui.element(ui.container(sidebar.panel())->placement)->placement.visible);
  ASSERT_TRUE(clickPlaybackText(sidebar));
  sidebar.update(.25f);
  ui.update();
  EXPECT_FALSE(app_ui::sideWindow(views, app_ui::SideWindow::Library).opened);

  SDL_Event drag{};
  drag.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  drag.button.button = SDL_BUTTON_LEFT;
  drag.button.x = panel.x + 100;
  drag.button.y = panel.y + 20;
  ASSERT_TRUE(ui.processEvent(drag));
  drag = {};
  drag.type = SDL_EVENT_MOUSE_MOTION;
  drag.motion.state = SDL_BUTTON_LMASK;
  drag.motion.x = panel.x + 450;
  drag.motion.y = panel.y + 100;
  ASSERT_TRUE(ui.processEvent(drag));
  app_ui::layoutSideWindows(ui, views);
  drag = {};
  drag.type = SDL_EVENT_MOUSE_BUTTON_UP;
  drag.button.button = SDL_BUTTON_LEFT;
  drag.button.x = panel.x + 450;
  drag.button.y = panel.y + 100;
  ASSERT_TRUE(ui.processEvent(drag));
  ui.update();
  const auto moved = ui.container(sidebar.panel())->outer;
  ASSERT_TRUE(state.custom);
  ASSERT_TRUE(sidebar.action({UIEventType::Click, {}, app_ui::CloseMusic}));
  ASSERT_TRUE(clickPlaybackText(sidebar));
  sidebar.resize();
  sidebar.update(.25f);
  ui.update();
  EXPECT_FLOAT_EQ(ui.container(sidebar.panel())->outer.x, moved.x);
  EXPECT_FLOAT_EQ(ui.container(sidebar.panel())->outer.y, moved.y);
  app_ui::showGamePanel(ui, views, app_ui::GamePanel::Library, true);
  sidebar.poll();
  EXPECT_TRUE(state.opened);
  EXPECT_TRUE(app_ui::sideWindow(views, app_ui::SideWindow::Library).opened);
  EXPECT_EQ(dm.music().playback, MusicPlayback::Playing);
  ASSERT_TRUE(app_ui::sideWindowAction(
      ui, views, {UIEventType::Click, componentRef(ComponentType::Button, state.returnButton),
                   app_ui::ReturnWindowToSidebar}));
  sidebar.update(.25f);
  ui.update();
  EXPECT_FALSE(state.custom);
  EXPECT_FALSE(app_ui::sideWindow(views, app_ui::SideWindow::Library).opened);
  EXPECT_FLOAT_EQ(ui.container(sidebar.panel())->outer.x, -12);
}
