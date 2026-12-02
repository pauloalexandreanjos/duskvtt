#include "app_ui.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace app_ui {
using namespace dusk;
using namespace dusk::ui;
namespace {
constexpr float DiceButtonSize = 32, DiceGroupWidth = 58, DiceRowHeight = 36;
constexpr float DiceRollWidth = 64, DiceRollGap = 8, DiceRowGap = 4;
constexpr float DiceBarWidth = 6 * DiceGroupWidth + DiceRollGap + DiceRollWidth;
constexpr float GamePanelBottom = 16;
constexpr float CommandsHeight = 236;
constexpr float RosterIconSize = 48, RosterIconGap = 8;

void layoutRightPanels(UIContext &ui, Views &v) {
  const float height = ui.container(v.gameWorkspace)->height;
  const float available = std::max(1.f, height - 68 - GamePanelBottom);
  const float commandsHeight = std::clamp(available - 112 - 16, 112.f, CommandsHeight);
  const auto commands = *ui.container(v.commands);
  const auto commandPlacement = ui.element(commands.placement)->placement;
  if (commands.width == 260 && commands.height == v.commandsAutoHeight &&
      commandPlacement.alignX == Alignment::End && commandPlacement.x == 16 &&
      commandPlacement.alignY == Alignment::End &&
      commandPlacement.y == GamePanelBottom) {
    if (commands.height != commandsHeight)
      ui.setContainerSize(v.commands, 260, commandsHeight);
    v.commandsAutoHeight = commandsHeight;
  }
  const float onlineHeight = std::max(
      112.f, std::min({350.f, height * .44f,
                      available - ui.container(v.commands)->height - 16}));
  const auto online = *ui.container(v.online);
  const auto onlinePlacement = ui.element(online.placement)->placement;
  if (online.width == 260 && online.height == v.onlineAutoHeight &&
      onlinePlacement.alignX == Alignment::End && onlinePlacement.x == 16 &&
      onlinePlacement.alignY == Alignment::Start && onlinePlacement.y == 68) {
    if (online.height != onlineHeight)
      ui.setContainerSize(v.online, 260, onlineHeight);
    v.onlineAutoHeight = onlineHeight;
  }
}

void updateDiceBar(UIContext &ui, Views &v) {
  for (size_t i = 0; i < v.diceCountLabels.size(); ++i)
    ui.setLabelText(v.diceCountLabels[i],
                    std::to_string(v.diceSelection.counts()[i]));
  ui.setButtonEnabled(v.rollDice, v.diceBarEnabled && !v.diceSelection.empty());
}

struct Builder {
  UIContext &ui;
  const JsonDocument &theme;
  bool ok = true;
  LabelId label(ContainerId parent, std::string text, Placement placement,
                bool title = false, Layer layer = Layer::Inner) {
    auto id = ui.createLabel(std::move(text));
    ui.setLabelStyle(id,
                     theme.styles.at("label").at(title ? "title" : "default"));
    ok &= bool(ui.addLabel(parent, id, layer, placement));
    return id;
  }
  ButtonId button(ContainerId parent, std::string text, uint32_t action,
                  Placement p) {
    auto id = ui.createButton(std::move(text), action);
    ui.setButtonStyle(id, theme.styles.at("button").at("default"));
    ok &= bool(ui.addButton(parent, id, Layer::Inner, p));
    return id;
  }
  ButtonId buttonAlt(ContainerId parent, std::string text, uint32_t action,
                  Placement p) {
    auto id = ui.createButton(std::move(text), action);
    ui.setButtonStyle(id, theme.styles.at("button").at("alt"));
    ok &= bool(ui.addButton(parent, id, Layer::Inner, p));
    return id;
  }
  ButtonId iconButton(ContainerId parent, const char *icon, uint32_t action,
                      Placement p, const char *hint, const char *style = "simple") {
    auto id = ui.createButton("", action);
    ui.setButtonStyle(id, theme.styles.at("button").at(style));
    ui.setButtonIcon(id, theme.resources.at(icon));
    ui.addHint(id, hint);
    ok &= bool(ui.addButton(parent, id, Layer::Inner, p));
    return id;
  }
  WindowHeader header(ContainerId parent, std::string title,
                      uint32_t closeAction = 0, size_t extraButtons = 0) {
    auto result = createWindowHeader(ui, theme, parent, std::move(title),
                                     closeAction, "Close", extraButtons);
    ok &= bool(result);
    return result;
  }
  InputId input(ContainerId parent, std::string hint, uint32_t action,
                Placement p) {
    auto id = ui.createInput(std::move(hint), action);
    ui.setInputStyle(id, theme.styles.at("input").at("default"));
    ok &= bool(ui.addInput(parent, id, Layer::Inner, p));
    return id;
  }
  CheckboxId checkbox(ContainerId parent, const char *text, uint32_t action,
                      Placement p) {
    auto id = ui.createCheckbox(false, action);
    ui.setCheckboxStyle(id, theme.styles.at("checkbox").at("default"));
    ok &= bool(ui.addCheckbox(parent, id, Layer::Inner, p));
    p.x += p.width + 10;
    p.y += (p.height - 24) / 2;
    p.width = 194;
    p.height = 24;
    label(parent, text, p);
    return id;
  }
  ContainerId panel(ContainerId parent, Placement p, StyleId style) {
    auto id = ui.createContainer(p.width, p.height);
    ui.setContainerStyle(id, style);
    ui.setHitBackground(id, true);
    ok &= bool(ui.addInnerContainer(parent, id, p));
    return id;
  }
  ContainerId scrollWindow(ContainerId parent, Placement p, StyleId style,
                           StyleId track, StyleId thumb) {
    const auto id = panel(parent, p, style);
    ok &= ui.setMargins(id, {48, 14, 14, 14});
    ok &= ui.setDraggable(id, true);
    ok &= ui.setDragRegion(id, {0, 0, 0, 38});
    ok &= ui.setResizable(id, true);
    ok &= ui.setSizeLimits(id, 260, 112);
    ok &= ui.setScrollable(id, true);
    ok &= ui.setScrollbarStyles(id, track, thumb);
    return id;
  }
  ContainerId dialog(ViewId view, const char *title, float height,
                     uint32_t closeAction, ButtonId &close) {
    auto panelId =
        panel(ui.rootContainer(view),
              {0, 0, 600, height, Alignment::Center, Alignment::Center},
              theme.styles.at("window").at("default-window"));
    ui.setMargins(panelId, {36, 20, 20, 20});
    close = header(panelId, title, closeAction).close;
    return panelId;
  }
};

std::string wrap(std::string_view text, float width,
                 const MeasureText &measure) {
  std::string result, line;
  for (size_t start = 0; start < text.size();) {
    size_t end = start + 1;
    while (end < text.size() &&
           (static_cast<unsigned char>(text[end]) & 0xc0) == 0x80)
      ++end;
    const auto character = text.substr(start, end - start);
    start = end;
    if (character == "\n") {
      result += line + '\n';
      line.clear();
      continue;
    }
    auto candidate = line + std::string(character);
    const float size =
        measure ? measure(candidate).w
                : float(std::count_if(
                      candidate.begin(), candidate.end(),
                      [](unsigned char c) { return (c & 0xc0) != 0x80; })) *
                      8;
    if (!line.empty() && size > width) {
      result += line + '\n';
      line.clear();
    }
    line += character;
  }
  return result + line;
}
float textHeight(std::string_view text, const MeasureText &measure) {
  if (measure)
    return measure(text).h + 12;
  return float(std::count(text.begin(), text.end(), '\n') + 1) * 20 + 12;
}
void updateLabel(UIContext &ui, LabelId id, std::string text) {
  ui.setLabelText(id, std::move(text));
}
Color playerColor(const vtt::Player &player) {
  const auto color = player.color();
  return Color(color.red / 255.f, color.green / 255.f, color.blue / 255.f, 1);
}
void updateLabelColor(UIContext &ui, LabelId id, Color color) {
  const auto previous = ui.label(id)->color;
  if (previous.red() != color.red() || previous.green() != color.green() ||
      previous.blue() != color.blue() || previous.alpha() != color.alpha())
    ui.setLabelColor(id, color);
}
std::string singleLine(std::string_view text, float width,
                       const MeasureText &measure) {
  auto result = wrap(text, width - 32, measure);
  if (const auto line = result.find('\n'); line != std::string::npos)
    result = result.substr(0, line) + "...";
  return result;
}
} // namespace

Placement commandButtonPlacement(size_t index) {
  constexpr size_t columns = 4;
  constexpr float size = 48, gap = 8;
  return {float(index % columns) * (size + gap),
          8 + float(index / columns) * (size + gap), size, size};
}

const SideWindowState &sideWindow(const Views &v, SideWindow id) {
  return v.sideWindows[size_t(id)];
}

bool registerSideWindow(UIContext &ui, Views &v, const JsonDocument &theme,
                        SideWindow id, ContainerId panel) {
  auto &state = v.sideWindows[size_t(id)];
  state.panel = panel;
  ui.setDraggable(panel, true);
  ui.setDragRegion(panel, {0, 0, 0, 38});
  state.returnButton = ui.createButton("", ReturnWindowToSidebar);
  ui.setButtonStyle(state.returnButton, theme.styles.at("button").at("none"));
  ui.setButtonIcon(state.returnButton, theme.resources.at("arrow-down-left"));
  ui.addHint(state.returnButton, "Return to sidebar");
  auto returnPlacement = windowHeaderButtonPlacement(1);
  returnPlacement.visible = false;
  const bool ok = bool(ui.addButton(panel, state.returnButton, Layer::Outer,
                                    returnPlacement));
  updateSideWindow(ui, v, id);
  return ok;
}

void updateSideWindow(UIContext &ui, Views &v, SideWindow id, float seconds) {
  auto &state = v.sideWindows[size_t(id)];
  const auto *container = ui.container(state.panel);
  if (!container)
    return;
  auto p = ui.element(container->placement)->placement;
  // DuskUI changes placement while dragging/resizing. Observe it before any
  // automatic layout so a user's first movement detaches the window.
  const auto &last = state.lastPlacement;
  if (state.placed && (state.opened || state.progress > 0) &&
      (p.x != last.x || p.y != last.y || p.alignX != last.alignX ||
       p.alignY != last.alignY || container->width != last.width ||
       container->height != last.height)) {
    state.custom = true;
    state.progress = state.opened ? 1 : 0;
  }
  if (!state.custom && std::isfinite(seconds) && seconds > 0) {
    const float step = std::min(seconds, .25f) / .22f;
    state.progress = state.opened ? std::min(1.f, state.progress + step)
                                 : std::max(0.f, state.progress - step);
  }
  if (!state.custom) {
    // The music marquee ends at y=46. Keep the panel just beneath it and
    // eight pixels above chat, with its left frame tucked beyond the screen.
    constexpr float top = 54, left = -12;
    const auto *workspace = ui.container(v.gameWorkspace);
    const float width = std::min(workspace->width, std::max(360.f, v.chatWidth + 28));
    const float height = std::max(180.f, workspace->height - v.chatHeight - 24 - top);
    const float eased = 1 - std::pow(1 - state.progress, 3);
    p.x = -width - 6 + (width + 6 + left) * eased;
    p.y = top;
    p.width = width;
    p.height = height;
    p.alignX = p.alignY = Alignment::Start;
    p.visible = state.opened || state.progress > 0;
  } else {
    p.width = container->width;
    p.height = container->height;
    p.visible = state.opened;
  }
  if (container->width != p.width || container->height != p.height)
    ui.setContainerSize(state.panel, p.width, p.height);
  ui.setPlacement(container->placement, p);
  ui.setVisible(ui.button(state.returnButton)->placement, state.custom);
  state.lastPlacement = p;
  state.placed = true;
}

void layoutSideWindows(UIContext &ui, Views &v) {
  for (size_t i = 0; i < v.sideWindows.size(); ++i)
    updateSideWindow(ui, v, SideWindow(i));
}

void showSideWindow(UIContext &ui, Views &v, SideWindow id, bool show,
                    bool immediate) {
  layoutSideWindows(ui, v);
  auto &state = v.sideWindows[size_t(id)];
  if (show && !state.custom) {
    for (size_t i = 0; i < v.sideWindows.size(); ++i) {
      auto &other = v.sideWindows[i];
      if (i == size_t(id) || other.custom)
        continue;
      other.opened = false;
      other.progress = 0;
      updateSideWindow(ui, v, SideWindow(i));
    }
  }
  state.opened = show;
  if (state.custom || immediate)
    state.progress = show ? 1 : 0;
  updateSideWindow(ui, v, id);
  ui.update();
}

bool sideWindowAction(UIContext &ui, Views &v, const UIEvent &event) {
  if (event.type != UIEventType::Click || event.actionId != ReturnWindowToSidebar)
    return false;
  for (size_t i = 0; i < v.sideWindows.size(); ++i) {
    auto &state = v.sideWindows[i];
    if (event.source != componentRef(ComponentType::Button, state.returnButton) ||
        !state.custom || !state.opened)
      continue;
    state.custom = false;
    state.placed = false;
    state.progress = 0;
    showSideWindow(ui, v, SideWindow(i), true);
    return true;
  }
  return false;
}

bool build(UIContext &ui, const JsonDocument &theme, Views &v,
           FontAtlasId chatFontAtlas, FontAtlasId rosterFontAtlas) {
  v.chatFontAtlas = chatFontAtlas;
  v.rosterFontAtlas = rosterFontAtlas;
  v.rosterLabelStyle = theme.styles.at("label").at("title");
  v.defaultRosterIcon = theme.resources.at("noface");
  Builder b{ui, theme};
  const auto chatStyle = theme.styles.at("container").at("chat-container");
  const auto panelStyle = theme.styles.at("container").at("basic-container");
  const auto windowStyle = theme.styles.at("window").at("default-window");
  const auto errorStyle = theme.styles.at("label").at("error");
  const auto scrollTrack = theme.styles.at("scrollbar").at("track");
  const auto scrollThumb = theme.styles.at("scrollbar").at("thumb");

  v.welcome = ui.createView("Choose your role");
  auto welcome = b.dialog(v.welcome, "DuskVTT", 270, CloseApplication,
                           v.welcomeClose);
  b.label(welcome, "Gather your party. Begin a new adventure.",
          {20, 16, 520, 30});
  b.button(welcome, "Be the DM", ChooseDM, {20, 72, 250, 48});
  b.button(welcome, "Join as Player", ChoosePlayer, {290, 72, 250, 48});
  b.label(welcome, "Host a campaign or join your DM's server.",
          {20, 148, 520, 30});

  v.dmSetup = ui.createView("DM campaign setup");
  auto dm = b.dialog(v.dmSetup, "Your campaign", 480, Cancel, v.dmSetupClose);
  b.label(dm, "Campaign name", {20, 12, 520, 28});
  v.campaignName =
      b.input(dm, "e.g. Lost Mine", NewCampaign, {20, 44, 520, 38});
  b.label(dm, "Your DM name (optional)", {20, 100, 520, 28});
  v.dmName = b.input(dm, "DM", NewCampaign, {20, 132, 520, 38});
  ui.setInputText(v.dmName, "DM");
  ui.addHint(v.dmName,
             "Shown in chat and Players Online. Up to 32 ASCII characters; blank uses DM.");
  b.label(dm, "Server port", {20, 192, 145, 32});
  v.port = b.input(dm, "20912", NewCampaign, {180, 190, 170, 38});
  ui.setInputText(v.port, std::to_string(vtt::DefaultPort));
  b.button(dm, "Start New Campaign", NewCampaign, {20, 252, 250, 48});
  v.continueButton =
      b.button(dm, "Continue Campaign", ContinueCampaign, {290, 252, 250, 48});
  ui.addHint(v.continueButton,
             "Open an existing campaign.json to continue as the DM.");
  v.dmError = b.label(dm, "", {20, 310, 520, 64});
  ui.setLabelStyle(v.dmError, errorStyle);
  b.button(dm, "Cancel", Cancel,
           {20, 8, 160, 40, Alignment::End, Alignment::End});

  v.playerLogin = ui.createView("Join campaign");
  auto login = b.dialog(v.playerLogin, "Join a campaign", 410, Cancel, v.loginClose);
  b.label(login, "Your name", {20, 6, 520, 28});
  v.name = b.input(login, "Adventurer name", Login, {20, 40, 520, 38});
  b.label(login, "Server address (IPv4:port)", {20, 92, 520, 28});
  v.address = b.input(login, "127.0.0.1:20912", Login, {20, 126, 520, 38});
  ui.setInputText(v.address, "127.0.0.1:20912");
  v.loginError = b.label(login, "", {20, 184, 520, 72});
  ui.setLabelStyle(v.loginError, errorStyle);
  v.login = b.button(login, "Login", Login,
                     {20, 8, 250, 42, Alignment::Start, Alignment::End});
  b.button(login, "Cancel", Cancel,
           {20, 8, 250, 42, Alignment::End, Alignment::End});

  v.game = ui.createView("Campaign");
  const auto gameRoot = ui.rootContainer(v.game);
  v.gameWorkspace = ui.createContainer(1280, 800);
  b.ok &= bool(ui.addInnerContainer(gameRoot, v.gameWorkspace,
                                    {0, 0, 1280, 800}));
  const auto game = v.gameWorkspace;
  v.tabletopElements = ui.createContainer(1280, 800);
  b.ok &= bool(ui.addInnerContainer(game, v.tabletopElements,
                                    {0, 0, 1280, 800}));
  ui.setFollowParentResize(v.tabletopElements, true);
  v.scene = ui.createCombo({"No scenes"}, ChooseGameScene);
  const auto sceneStyle = theme.styles.at("combo").at("default");
  ui.setComboStyle(v.scene, sceneStyle);
  const auto sceneFont = ui.style(sceneStyle)->font;
  ui.setComboFont(v.scene,
                  sceneFont != INVALID_FONT ? sceneFont : theme.defaultFont);
  ui.setComboScrollbarStyles(v.scene, scrollTrack, scrollThumb);
  ui.addHint(v.scene, "Current scene");
  b.ok &= bool(ui.addCombo(
      game, v.scene, Layer::Inner,
      {0, 16, 240, 42, Alignment::Center, Alignment::Start, false}));
  v.status = b.label(game, "", {16, 60, 460, 28});
  // b.label(game, "Board: drag to pan | wheel to zoom", {16, 92, 460, 28});
  v.sceneNamePanel = b.panel(game,
      {0, 16, 240, 42, Alignment::Center, Alignment::Start}, chatStyle);
  v.currentSceneName = b.label(v.sceneNamePanel, "No scenes", {12, 11, 216, 24});
  ui.setLabelColor(v.currentSceneName, Color::white());
  ui.setVisible(ui.container(v.sceneNamePanel)->placement, false);
  v.zoomIn = b.iconButton(game, "zoom-in", ZoomIn,
                          {768, 21, 32, 32}, "Zoom in", "zoom-icon");
  v.zoomControls = ui.createContainer(92, 32);
  b.ok &= bool(ui.addInnerContainer(game, v.zoomControls, {420, 21, 92, 32}));
  v.fitBoard = b.buttonAlt(v.zoomControls, "Fit", FitBoard, {0, 0, 46, 32});
  ui.addHint(v.fitBoard, "Fit board to screen");
  v.zoomOut = b.iconButton(v.zoomControls, "zoom-out", ZoomOut,
                           {60, 0, 32, 32}, "Zoom out", "zoom-icon");
  v.gameError = b.label(game, "", {16, 178, 540, 54});
  ui.setLabelStyle(v.gameError, errorStyle);

  v.chat = b.panel(
      game,
      {16, GamePanelBottom, v.chatWidth, v.chatHeight, Alignment::Start, Alignment::End},
      chatStyle);
  const auto chatTitle = b.label(v.chat, "Chat", {12, 6, 180, 24});
  v.messages = ui.createContainer(v.chatWidth - 24, v.chatHeight - 84);
  ui.setScrollable(v.messages, true);
  ui.setScrollbarStyles(v.messages, scrollTrack, scrollThumb);
  ui.setHitBackground(v.messages, true);
  auto messageElement = ui.addInnerContainer(
      v.chat, v.messages, {12, 32, v.chatWidth - 24, v.chatHeight - 84});
  b.ok &= bool(messageElement);
  v.messagesElement = messageElement.value;
  v.chatMessageStyle = theme.styles.at("label").at("default");
  ui.setLabelFontAtlas(chatTitle, v.chatFontAtlas);
  v.rosterButtonStyle = theme.styles.at("button").at("none");
  v.chatLogStyle = theme.styles.at("label").at("system");
  v.chatRollStyle = theme.styles.at("label").at("roll");
  v.chatInput = b.input(
      v.chat, "Message or /roll 1d20", SendChat,
      {12, 10, v.chatWidth - 108, 32, Alignment::Start, Alignment::End});
  ui.addHint(v.chatInput,
             "Press Enter to send. Mix dice with +, e.g. /roll 2d4 + 1d6.");
  v.chatInputElement = ui.input(v.chatInput)->placement;
  auto send = b.buttonAlt(v.chat, "Send", SendChat,
                       {12, 10, 76, 32, Alignment::End, Alignment::End});
  ui.setButtonFont(send, ui.style(v.chatMessageStyle)->font);
  v.sendElement = ui.button(send)->placement;

  v.online = b.scrollWindow(game, {16, 68, 260, 260, Alignment::End},
                             theme.styles.at("container").at("players-online"),
                             scrollTrack, scrollThumb);
  v.onlineAutoHeight = ui.container(v.online)->height;
  v.onlineClose = b.header(v.online, "Players Online", HidePlayers).close;
  v.roster = ui.createContainer(232, 0);
  ui.setHitBackground(v.roster, true);
  b.ok &= bool(ui.addInnerContainer(v.online, v.roster, {0, 0, 232, 0}));

  v.library = b.scrollWindow(game, {16, 380, 260, 300, Alignment::End},
                              windowStyle, scrollTrack, scrollThumb);
  v.libraryClose = b.header(v.library, "Library", CloseLibrary, 1).close;
  b.ok &= registerSideWindow(ui, v, theme, SideWindow::Library, v.library);

  v.commands = b.scrollWindow(game,
      {16, GamePanelBottom, 260, CommandsHeight, Alignment::End, Alignment::End},
      windowStyle, scrollTrack, scrollThumb);
  ui.setMargins(v.commands, {40,20,20,20});
  const auto commandsHeader = b.header(v.commands, "DM Commands", HideCommands);
  v.commandsClose = commandsHeader.close;
  v.commandTitle = commandsHeader.title;
  v.openLibrary = b.button(game, "Library", OpenLibrary,
                            {16, 16, 96, 36, Alignment::End});
  ui.addHint(v.openLibrary, "Show or hide Library");
  v.startServer = b.iconButton(v.commands, "door-open", StartServer,
                               commandButtonPlacement(0), "Start Server");
  v.openSceneCreator = b.iconButton(v.commands, "map", OpenSceneCreator,
                                    commandButtonPlacement(1), "Scene Creator");
  v.characterBuilder = b.iconButton(v.commands, "hammer", OpenCharacterBuilder,
                                    commandButtonPlacement(2), "Character Sheet Builder");
  v.characterSheet = b.iconButton(v.commands, "clipboard", OpenCharacterSheet,
                                  commandButtonPlacement(1), "Character Sheet");
  ui.setVisible(ui.button(v.characterSheet)->placement, false);
  v.stopServer = b.iconButton(v.commands, "door-closed", StopServer,
                              commandButtonPlacement(0), "Stop Server");
  ui.setVisible(ui.button(v.stopServer)->placement, false);
  v.endSession = b.iconButton(v.commands, "arrow-up-right", EndSession,
                              commandButtonPlacement(7), "End Session");
  v.requestRoll = b.iconButton(v.commands, "dice", OpenRollRequest,
                               commandButtonPlacement(5), "Request Roll");
  v.cancelRollRequests = b.iconButton(v.commands, "dice-cancel", CancelRollRequests,
                                      commandButtonPlacement(6), "Cancel Rolls");
  v.musicToggle = b.iconButton(v.commands, "music-note", ToggleMusic,
                               commandButtonPlacement(3), "Music Player");
  v.logout = b.iconButton(v.commands, "arrow-up-right", Logout,
                           commandButtonPlacement(0), "Logout");
  ui.setVisible(ui.button(v.logout)->placement, false);
  v.toggleLighting = b.iconButton(v.commands, "torch", ToggleSceneLighting,
                                   commandButtonPlacement(8), "Turn lighting on");
  v.reopenCommands = b.button(game, "Commands", ShowCommands,
                               {224, 16, 96, 36, Alignment::End});
  v.reopenOnline = b.button(game, "Players", ShowPlayers,
                             {120, 16, 96, 36, Alignment::End});
  ui.addHint(v.reopenCommands, "Reopen the commands panel");
  ui.addHint(v.reopenOnline, "Reopen Players Online");
  ui.setVisible(ui.button(v.reopenCommands)->placement, false);
  ui.setVisible(ui.button(v.reopenOnline)->placement, false);

  v.diceBar = ui.createContainer(DiceBarWidth, DiceRowHeight);
  b.ok &= bool(ui.addInnerContainer(game, v.diceBar,
      {0, 16, DiceBarWidth, DiceRowHeight, Alignment::Center, Alignment::End}));
  for (size_t i = 0; i < v.diceButtons.size(); ++i) {
    const auto sides = std::to_string(vtt::AnimatedDiceSides[i]);
    const auto resource = theme.resources.at("die-d" + sides);
    Style dieStyle;
    dieStyle.backgroundType = BackgroundType::Texture;
    dieStyle.resource = resource;
    dieStyle.hoverHSV = HSVFilter{0, 1, 1.15f};
    dieStyle.pressedHSV = HSVFilter{0, 1, .85f};
    const auto *frame = ui.resource(resource)->spriteState.currentFrame();
    const float h = frame ? DiceButtonSize * frame->source.h / frame->source.w
                          : DiceButtonSize;
    v.diceCountLabels[i] = b.label(v.diceBar, "0", {i * DiceGroupWidth, 6, 22, 24});
    const auto button = ui.createButton("", SelectD4 + uint32_t(i));
    ui.setButtonStyle(button, ui.createStyle(dieStyle));
    ui.addHint(button, "D" + sides + ": left click adds, right click removes (0-20).");
    b.ok &= bool(ui.addButton(v.diceBar, button, Layer::Inner,
        {i * DiceGroupWidth + 24, (DiceRowHeight - h) / 2, DiceButtonSize, h}));
    v.diceButtons[i] = button;
  }
  v.rollDice = b.button(v.diceBar, "Roll", RollSelectedDice,
                       {6 * DiceGroupWidth + DiceRollGap, 4, DiceRollWidth, 28});
  ui.setButtonEnabled(v.rollDice, false);

  // Keep the game visible under a full-root overlay. Disabling the sibling
  // workspace also prevents keyboard focus from reaching game controls.
  Style backdrop;
  backdrop.backgroundType = BackgroundType::SolidColor;
  backdrop.backgroundColor = Color(0, 0, 0, .5f);
  v.exitModal = ui.createContainer(1280, 800);
  ui.setContainerStyle(v.exitModal, ui.createStyle(backdrop));
  ui.setHitBackground(v.exitModal, true);
  b.ok &= bool(ui.addOuterContainer(gameRoot, v.exitModal,
                                    {0, 0, 1280, 800}));
  v.exitWindow = b.panel(
      v.exitModal, {0, 0, 520, 240, Alignment::Center, Alignment::Center},
      windowStyle);
  ui.setMargins(v.exitWindow, {36, 20, 20, 20});
  const auto exitHeader = b.header(v.exitWindow, "Close DuskVTT?", CancelExit);
  v.exitClose = exitHeader.close;
  v.exitTitle = exitHeader.title;
  v.exitMessage = b.label(v.exitWindow, "Do you want to close the application?",
                          {20, 24, 440, 48});
  v.endSessionTitle = b.header(v.exitWindow, "End Session?", 0, 1).title;
  v.endSessionMessage =
      b.label(v.exitWindow, "End this session and disconnect all players?",
              {20, 24, 440, 48});
  ui.setVisible(ui.label(v.endSessionTitle)->placement, false);
  ui.setVisible(ui.label(v.endSessionMessage)->placement, false);
  v.cancelExit = b.button(v.exitWindow, "Cancel", CancelExit,
                          {20, 12, 210, 42, Alignment::Start, Alignment::End});
  v.confirmExit = b.button(v.exitWindow, "Confirm", ConfirmExit,
                           {20, 12, 210, 42, Alignment::End, Alignment::End});
  ui.setVisible(ui.container(v.exitModal)->placement, false);

  v.sceneEditor = ui.createView("Scene creator");
  auto editor = ui.rootContainer(v.sceneEditor);
  v.editorWorkspace = ui.createContainer(1280, 800);
  b.ok &=
      bool(ui.addInnerContainer(editor, v.editorWorkspace, {0, 0, 1280, 800}));
  v.backFromScenes = b.button(v.editorWorkspace, "Back to Game",
                              CloseSceneCreator, {16, 16, 150, 42});
  b.label(v.editorWorkspace, "Scene Creator", {186, 24, 360, 30}, true);
  b.button(v.editorWorkspace, "Fit Scene", FitScene,
           {16, 16, 140, 42, Alignment::End});
  v.selectedSceneName = b.label(v.editorWorkspace, "Select a scene to preview",
                                {316, 76, 900, 36}, true);
  v.addWall = b.button(v.editorWorkspace, "Add Wall", AddSceneWall,
                        {316, 110, 140, 36});
  v.addLight = b.button(v.editorWorkspace, "Add Light Source", AddSceneLight,
                         {468, 110, 190, 36});
  ui.addHint(v.addWall, "Draw a rectangular wall in this scene");
  ui.addHint(v.addLight, "Place a named light source in this scene");
  v.sceneToolHint = b.label(v.editorWorkspace, "Drag to pan | wheel to zoom",
                             {316, 152, 900, 28});
  v.sceneError = b.label(v.editorWorkspace, "",
                         {316, 16, 900, 52, Alignment::Start, Alignment::End});
  ui.setLabelStyle(v.sceneError, errorStyle);
  v.sceneSidebar = b.panel(v.editorWorkspace, {16, 76, 280, 708}, panelStyle);
  b.header(v.sceneSidebar, "Scenes", 0, 1);
  v.addScene = b.iconButton(v.sceneSidebar, "new", AddScene, {226, 10, 40, 40},
                            "Add a new scene");
  v.sceneList = ui.createContainer(256, 274);
  b.ok &= bool(
      ui.addInnerContainer(v.sceneSidebar, v.sceneList, {12, 60, 256, 274}));
  ui.setScrollable(v.sceneList, true);
  ui.setHitBackground(v.sceneList, true);
  ui.setScrollbarStyles(v.sceneList, scrollTrack, scrollThumb);
  b.label(v.sceneList, "No scenes yet.", {4, 4, 230, 28});
  b.label(v.sceneList, "Use + to add a scene.", {4, 34, 230, 28});
  v.mainScene = b.button(v.sceneSidebar, "Set as Main Scene", SetMainScene,
                          {14, 308, 252, 38, Alignment::Start, Alignment::End});
  ui.addHint(v.mainScene, "Show this scene first when opening the campaign");
  ui.setButtonEnabled(v.mainScene, false);
  v.sceneGridless = b.checkbox(v.sceneSidebar, "Gridless (no tokens)",
                               ToggleSceneGridless,
                               {14, 248, 48, 48, Alignment::Start, Alignment::End});
  ui.setCheckboxEnabled(v.sceneGridless, false);
  b.label(v.sceneSidebar, "Tile size (image pixels)",
          {14, 202, 252, 28, Alignment::Start, Alignment::End});
  v.tileSize = b.input(v.sceneSidebar, "e.g. 64", EditTileSize,
                       {14, 154, 252, 38, Alignment::Start, Alignment::End});
  v.tileHint = b.label(v.sceneSidebar, "Square tiles only.",
          {14, 122, 252, 24, Alignment::Start, Alignment::End});
  v.tileSizeHint = b.label(v.sceneSidebar, "Size must be greater than 0.",
          {14, 96, 252, 24, Alignment::Start, Alignment::End});
  ui.setEnabled(ui.input(v.tileSize)->placement, false);
  const auto distanceUnitCombo = [&](ContainerId parent, uint32_t action, Placement p) {
    const auto combo = ui.createCombo({"mt", "inch"}, action, 2);
    ui.setComboStyle(combo, sceneStyle);
    ui.setComboFont(combo, sceneFont != INVALID_FONT ? sceneFont : theme.defaultFont);
    b.ok &= bool(ui.addCombo(parent, combo, Layer::Inner, p));
    return combo;
  };
  b.label(v.sceneSidebar, "Distance per tile", {14, 58, 252, 28, Alignment::Start, Alignment::End});
  v.tileDistance = b.input(v.sceneSidebar, "e.g. 5", EditTileDistance,
                           {14, 12, 140, 38, Alignment::Start, Alignment::End});
  v.tileDistanceUnit = distanceUnitCombo(v.sceneSidebar, EditTileDistance,
                          {162, 12, 104, 38, Alignment::Start, Alignment::End});
  ui.setEnabled(ui.input(v.tileDistance)->placement, false);
  ui.setEnabled(ui.combo(v.tileDistanceUnit)->placement, false);
  v.sceneButtonStyle = theme.styles.at("button").at("default");
  auto selectedStyle = *ui.style(v.sceneButtonStyle);
  selectedStyle.text = Color(1, .82f, .35f, 1);
  v.selectedSceneStyle = ui.createStyle(selectedStyle);
  v.sceneScrollTrack = scrollTrack;
  v.sceneScrollThumb = scrollThumb;

  // The outer backdrop blocks input and dims the entire editor. Disabling its
  // sibling workspace also excludes background controls from keyboard focus.
  v.sceneModal = ui.createContainer(1280, 800);
  ui.setContainerStyle(v.sceneModal, chatStyle);
  ui.setHitBackground(v.sceneModal, true);
  b.ok &= bool(ui.addOuterContainer(editor, v.sceneModal, {0, 0, 1280, 800}));
  auto newScene = b.panel(
      v.sceneModal, {0, 0, 600, 520, Alignment::Center, Alignment::Center},
      theme.styles.at("window").at("default-window"));
  ui.setMargins(newScene, {36, 20, 20, 20});
  v.newSceneClose = b.header(newScene, "New Scene", CancelScene).close;
  b.label(newScene, "Scene name", {20, 8, 520, 28});
  v.sceneName =
      b.input(newScene, "e.g. Forest clearing", CreateScene, {20, 42, 520, 38});
  v.browseSceneImage =
      b.button(newScene, "Choose Image", ChooseSceneImage, {20, 102, 180, 40});
  v.sceneImageName =
      b.label(newScene, "No image selected", {214, 104, 326, 64});
  v.newSceneGridless = b.checkbox(newScene, "Gridless (no tokens)", 0,
                                   {20, 178, 48, 48});
  v.newSceneMain = b.checkbox(newScene, "Main scene", 0,
                               {290, 178, 48, 48});
  ui.addHint(v.newSceneMain, "Show this scene first when opening the campaign");
  b.label(newScene, "Distance per tile", {20, 236, 520, 28});
  v.newTileDistance = b.input(newScene, "e.g. 5", CreateScene, {20, 270, 350, 38});
  ui.setInputText(v.newTileDistance, "1");
  v.newTileDistanceUnit = distanceUnitCombo(newScene, 0, {384, 270, 156, 38});
  v.sceneModalError = b.label(newScene, "", {20, 316, 520, 62});
  ui.setLabelStyle(v.sceneModalError, errorStyle);
  v.createScene = b.button(newScene, "Create", CreateScene,
                           {20, 8, 250, 42, Alignment::Start, Alignment::End});
  v.cancelScene = b.button(newScene, "Cancel", CancelScene,
                           {20, 8, 250, 42, Alignment::End, Alignment::End});
  ui.setVisible(ui.container(v.sceneModal)->placement, false);
  return b.ok && ui.changeView(v.welcome);
}

void resize(UIContext &ui, Views &v, float width, float height) {
  ui.setViewport(width, height);
  ui.setContainerSize(v.gameWorkspace, width, height);
  // The scene selector is 240 pixels wide and centered; keep an 8-pixel gap.
  ui.setPlacement(ui.button(v.zoomIn)->placement,
                  {width / 2 + 128, 21, 32, 32});
  ui.setPlacement(ui.container(v.zoomControls)->placement,
                  {width / 2 - 220, 21, 92, 32});
  // Reopening Commands must remain possible beside the zoom controls on narrow windows.
  auto reopen = ui.element(ui.button(v.reopenCommands)->placement)->placement;
  reopen.alignX = width < 976 ? Alignment::Start : Alignment::End;
  reopen.x = width < 976 ? 16 : 224;
  ui.setPlacement(ui.button(v.reopenCommands)->placement, reopen);
  ui.setPlacement(ui.container(v.gameWorkspace)->placement,
                  {0, 0, width, height, Alignment::Start, Alignment::Start,
                   true,
                   !v.exitModalOpen && !v.pdfPageModalOpen &&
                       !v.entityModalOpen && !v.itemModalOpen});
  if (v.pdfPageModal.valid()) {
    ui.setContainerSize(v.pdfPageModal, width, height);
    ui.setPlacement(ui.container(v.pdfPageModal)->placement,
                    {0, 0, width, height, Alignment::Start, Alignment::Start,
                     v.pdfPageModalOpen});
  }
  ui.setContainerSize(v.exitModal, width, height);
  ui.setPlacement(ui.container(v.exitModal)->placement,
                  {0, 0, width, height, Alignment::Start, Alignment::Start,
                   v.exitModalOpen});
  v.chatWidth = std::min(480.f, width * .46f);
  // Keep the compact bar between the bottom panels. Wrap on narrow windows
  // and give chat the remaining width so no controls overlap.
  constexpr float panelGap = 12, commandsWidth = 260, screenMargin = 16;
  const float available = width - 2 * screenMargin - commandsWidth -
                          v.chatWidth - 2 * panelGap;
  const unsigned columns = available >= DiceBarWidth ? 6 : 3;
  const float barWidth = columns * DiceGroupWidth + DiceRollGap + DiceRollWidth;
  const float lastRowY = (6 / columns - 1) * (DiceRowHeight + DiceRowGap);
  const float barHeight = lastRowY + DiceRowHeight;
  v.chatWidth = std::min(v.chatWidth, width - 2 * screenMargin - commandsWidth -
                                      2 * panelGap - barWidth);
  const float left = screenMargin + v.chatWidth;
  const float right = width - screenMargin - commandsWidth;
  ui.setContainerSize(v.diceBar, barWidth, barHeight);
  ui.setPlacement(ui.container(v.diceBar)->placement,
                   {(left + right - barWidth) / 2, screenMargin, barWidth, barHeight,
                    Alignment::Start, Alignment::End});
  for (size_t i = 0; i < v.diceButtons.size(); ++i) {
    const float x = (i % columns) * DiceGroupWidth;
    const float y = (i / columns) * (DiceRowHeight + DiceRowGap);
    ui.setPlacement(ui.label(v.diceCountLabels[i])->placement, {x, y + 6, 22, 24});
    const auto element = ui.button(v.diceButtons[i])->placement;
    const float h = ui.element(element)->placement.height;
    ui.setPlacement(element, {x + 24, y + (DiceRowHeight - h) / 2, DiceButtonSize, h});
  }
  ui.setPlacement(ui.button(v.rollDice)->placement,
                   {columns * DiceGroupWidth + DiceRollGap, lastRowY + 4, DiceRollWidth, 28});
  v.chatHeight = std::min(220.f, height * .28f);
  ui.setContainerSize(v.chat, v.chatWidth, v.chatHeight);
  ui.setContainerSize(v.messages, v.chatWidth - 24, v.chatHeight - 84);
  ui.setPlacement(v.messagesElement,
                  {12, 32, v.chatWidth - 24, v.chatHeight - 84});
  ui.setPlacement(v.chatInputElement, {12, 10, v.chatWidth - 108, 32,
                                       Alignment::Start, Alignment::End});
  layoutRightPanels(ui, v);
  layoutSideWindows(ui, v);
  v.editorWidth = width;
  ui.setContainerSize(v.editorWorkspace, width, height);
  ui.setPlacement(ui.container(v.editorWorkspace)->placement,
                  {0, 0, width, height, Alignment::Start, Alignment::Start,
                   true, !v.sceneModalOpen});
  ui.setContainerSize(v.sceneSidebar, 280, height - 92);
  ui.setContainerSize(v.sceneList, 256, height - 526);
  ui.setPlacement(ui.container(v.sceneList)->placement,
                  {12, 60, 256, height - 526});
  ui.setContainerSize(v.sceneModal, width, height);
  ui.setPlacement(ui.container(v.sceneModal)->placement,
                  {0, 0, width, height, Alignment::Start, Alignment::Start,
                   v.sceneModalOpen});
  ui.setPlacement(ui.label(v.selectedSceneName)->placement,
                  {316, 76, width - 340, 36});
  ui.setPlacement(ui.label(v.sceneToolHint)->placement,
                  {316, 152, width - 340, 28});
  ui.setPlacement(ui.label(v.sceneError)->placement,
                  {316, 16, width - 340, 52, Alignment::Start, Alignment::End});
  ui.update();
}

void refresh(UIContext &ui, Views &v, const vtt::Session &s,
             MeasureText measure, MeasureText measureChat,
             MeasureText measureRoster) {
  const auto &rosterMeasure = measureRoster ? measureRoster : measure;
  std::vector<uint64_t> playerIds;
  for (const auto &player : s.players()) playerIds.push_back(player.id);
  if (v.rosterContextPlayer && ui.contextMenuOpen()) {
    const auto player = std::find_if(s.players().begin(), s.players().end(),
        [&](const auto &p) { return p.id == *v.rosterContextPlayer; });
    const bool available = player != s.players().end() && !s.syncingAssets() &&
        vtt::findCharacter(s.characters(), player->name.view());
    if (playerIds != v.rosterPlayerIds || s.mode() != vtt::Mode::DM ||
        available != v.rosterContextSheetAvailable ||
        (s.connection() == vtt::Connection::Hosting) != v.rosterContextHosting)
      ui.closeContextMenu();
  }
  if (!ui.contextMenuOpen()) v.rosterContextPlayer.reset();
  if (v.rosterTokenContextPlayer && ui.contextMenuOpen()) {
    std::vector<uint32_t> owned;
    if (s.mode() == vtt::Mode::DM) {
      for (uint32_t i = 0; i < v.dmResources.size(); ++i)
        if (v.dmResources[i].valid()) owned.push_back(i);
    } else {
      for (const auto &token : s.entities())
        if (vtt::tokenOwnedBy(token, s.name()))
          owned.push_back(token.id);
    }
    if (*v.rosterTokenContextPlayer != s.playerId() ||
        playerIds != v.rosterPlayerIds || owned != v.rosterMenuTokens ||
        !s.inCampaign())
      ui.closeContextMenu();
  }
  if (!ui.contextMenuOpen()) {
    v.rosterTokenContextPlayer.reset();
    v.rosterMenuTokens.clear();
  }
  v.rosterPlayerIds = std::move(playerIds);
  v.diceBarEnabled = s.inCampaign();
  ui.setButtonEnabled(v.openLibrary, s.inCampaign() && s.campaign().has_value());
  for (const auto button : v.diceButtons)
    ui.setButtonEnabled(button, v.diceBarEnabled);
  updateDiceBar(ui, v);
  const bool dm = s.mode() == vtt::Mode::DM;
  const auto *lightingScene = s.activeScene();
  const bool canLight = dm && s.campaign() && lightingScene && lightingScene->allowsTokens();
  ui.setVisible(ui.button(v.toggleLighting)->placement, dm);
  ui.setButtonEnabled(v.toggleLighting, canLight);
  ui.addHint(v.toggleLighting, lightingScene && lightingScene->lighting.enabled
                                  ? "Turn lighting off" : "Turn lighting on");
  ui.setVisible(ui.button(v.musicToggle)->placement, dm);
  ui.setButtonEnabled(v.musicToggle, dm && s.campaign().has_value());
  const bool hosting = s.connection() == vtt::Connection::Hosting;
  for (const auto button : {v.requestRoll, v.cancelRollRequests}) {
    ui.setVisible(ui.button(button)->placement, dm);
    ui.setButtonEnabled(button, dm && hosting);
  }
  ui.setVisible(ui.button(v.startServer)->placement, dm && !hosting);
  ui.setVisible(ui.button(v.stopServer)->placement, dm && hosting);
  // Keep the active scene first when rebuilding: DuskUI combos currently
  // expose selection as read-only. Stable IDs remain separate from labels.
  std::vector<uint32_t> ids;
  std::vector<std::string> names;
  if (const auto *active = s.activeScene()) {
    ids.push_back(active->id);
    names.push_back(active->name);
  }
  for (const auto &scene : s.scenes()) {
    if (scene.id == s.activeSceneId())
      continue;
    ids.push_back(scene.id);
    names.push_back(scene.name);
  }
  if (ids != v.gameSceneIds || names != v.gameSceneNames) {
    const auto old = *ui.combo(v.scene);
    ui.remove(old.placement);
    v.scene = ui.createCombo(names.empty() ? std::vector<std::string>{"No scenes"}
                                          : names, ChooseGameScene);
    ui.setComboStyle(v.scene, old.style);
    ui.setComboFont(v.scene, old.font);
    ui.setComboScrollbarStyles(v.scene, old.scrollbarTrackStyle,
                               old.scrollbarThumbStyle);
    ui.addHint(v.scene, "Current scene");
    ui.addCombo(v.gameWorkspace, v.scene, Layer::Inner,
                {0, 16, 240, 42, Alignment::Center, Alignment::Start});
    v.gameSceneIds = std::move(ids);
    v.gameSceneNames = std::move(names);
  }
  ui.setVisible(ui.combo(v.scene)->placement, dm);
  ui.setVisible(ui.container(v.sceneNamePanel)->placement,
                s.mode() == vtt::Mode::Player && s.inCampaign());
  updateLabel(ui, v.currentSceneName,
              singleLine(s.activeScene() ? s.activeScene()->name : "No scenes",
                         240, measure));
  ui.setEnabled(ui.combo(v.scene)->placement, dm && !s.scenes().empty());
  ui.setVisible(ui.button(v.openSceneCreator)->placement, dm);
  ui.setButtonEnabled(v.openSceneCreator, dm && s.campaign().has_value());
  ui.setVisible(ui.button(v.characterBuilder)->placement, dm);
  ui.setButtonEnabled(v.characterBuilder, dm && s.campaign().has_value());
  ui.setVisible(ui.button(v.characterSheet)->placement, !dm);
  ui.setButtonEnabled(v.characterSheet, s.inCampaign() && !s.syncingAssets() &&
                       vtt::findCharacter(s.characters(), s.name()));
  ui.setButtonEnabled(v.startServer, dm);
  ui.setButtonEnabled(v.stopServer, dm);
  const bool player = s.mode() == vtt::Mode::Player;
  ui.setVisible(ui.button(v.endSession)->placement, dm);
  ui.setButtonEnabled(v.endSession, dm);
  ui.setVisible(ui.button(v.logout)->placement, player);
  ui.setButtonEnabled(v.logout, player);
  const bool connecting = s.connection() == vtt::Connection::Connecting ||
                          s.connection() == vtt::Connection::Synchronizing;
  ui.setButtonEnabled(v.login, !connecting);
  updateLabel(ui, v.commandTitle, dm ? "DM Commands" : "Player Commands");
  std::string status;
  if (!dm && s.connection() == vtt::Connection::Joined)
    status = s.syncingAssets() ? "Syncing campaign assets..."
                               : "Connected to campaign";
  updateLabel(ui, v.status, status);
  updateLabel(ui, v.dmError, wrap(s.error(), 500, measure));
  updateLabel(
      ui, v.loginError,
      wrap(s.connection() == vtt::Connection::Synchronizing
               ? "Syncing campaign assets... " +
                     std::to_string(s.syncedAssetBytes() / 1024) + " / " +
                     std::to_string(s.requestedAssetBytes() / 1024) + " KiB"
               : (connecting ? "Connecting to campaign..." : s.error()),
           500, measure));
  updateLabel(ui, v.gameError, wrap(s.error(), 520, measure));

  // Each roster row owns its label and hit targets, keeping all 17 players
  // within the parent container's child capacity.
  for (size_t i = v.rosterRows.size(); i < s.players().size(); ++i) {
    const auto group = ui.createContainer(214, 32);
    if (!ui.addInnerContainer(v.roster, group, {0, 0, 214, 32}))
      return;
    const auto label = ui.createLabel("");
    ui.setLabelStyle(label, v.rosterLabelStyle);
    ui.setLabelFontAtlas(label, v.rosterFontAtlas);
    const auto placed =
        ui.addLabel(group, label, Layer::Inner, {0, 0, 214, 30});
    if (!placed)
      return;
    v.rosterGroups.push_back(group);
    v.rosterRows.push_back({label, placed.value});
    const auto button = ui.createButton("", OpenPlayerCharacterSheet);
    ui.setButtonStyle(button, v.rosterButtonStyle);
    if (!ui.addButton(group, button, Layer::Outer, {0, 0, 214, 30}))
      return;
    v.rosterSheetButtons.push_back(button);
    const auto icon = ui.createButton("", OpenRosterTokens);
    ui.setButtonStyle(icon, v.rosterButtonStyle);
    if (!ui.addButton(group, icon, Layer::Inner,
                      {0, 0, RosterIconSize, RosterIconSize}))
      return;
    v.rosterTokenButtons.push_back(icon);
    v.rosterPlayerNames.emplace_back();
    ui.addHint(button, "Right-click for character sheet and player options");
  }
  float rosterY = 0;
  for (size_t i = 0; i < v.rosterRows.size(); ++i) {
    const auto row = v.rosterRows[i];
    const bool visible = i < s.players().size();
    ui.setVisible(ui.container(v.rosterGroups[i])->placement, visible);
    ui.setVisible(row.element, visible);
    const auto sheetButton = v.rosterSheetButtons[i];
    const auto hit = ui.button(sheetButton)->placement;
    const auto icon = v.rosterTokenButtons[i];
    ui.setVisible(hit, visible && dm);
    ui.setVisible(ui.button(icon)->placement, visible);
    v.rosterPlayerNames[i] =
        visible ? std::string(s.players()[i].name.view()) : "";
    if (!visible)
      continue;
    const auto &player = s.players()[i];
    const auto *token = vtt::rosterToken(s.entities(), player.name.view());
    auto resource = player.id == 0
        ? v.dmResources[s.dmIcon()]
        : token ? v.tokenResources[token->portrait] : ResourceId{};
    if (!resource.valid())
      resource = v.defaultRosterIcon;
    const bool hasIcon = resource.valid();
    ui.setVisible(ui.button(icon)->placement, hasIcon);
    if (hasIcon) {
      ui.setButtonIcon(icon, resource);
      ui.addHint(icon,
                 player.id == 0
                     ? (dm ? "Choose your DM icon" : "DM icon")
                     : !token ? "No token assigned yet"
                     : player.id == s.playerId()
                     ? "Choose your displayed token"
                     : "Assigned token for " + std::string(player.name.view()));
    }
    const float inset = hasIcon ? RosterIconSize + RosterIconGap : 0.f;
    std::string line(player.name.view());
    if (player.id == 0)
      line += " (DM)";
    else if (player.id == s.playerId())
      line += " (you)";
    const auto text = wrap(line, 204 - inset, rosterMeasure);
    updateLabel(ui, row.label, text);
    updateLabelColor(ui, row.label, playerColor(player));
    const float labelHeight = rosterMeasure
        ? rosterMeasure(text).h
        : float(std::count(text.begin(), text.end(), '\n') + 1) * 28;
    const float height = std::max(hasIcon ? RosterIconSize : 28.f, labelHeight) + 4;
    ui.setPlacement(ui.container(v.rosterGroups[i])->placement,
                    {0, rosterY, 214, height});
    ui.setPlacement(row.element,
                    {inset, (height - labelHeight) / 2, 214 - inset, labelHeight});
    ui.setPlacement(ui.button(icon)->placement,
                    {0, (height - RosterIconSize) / 2,
                     RosterIconSize, RosterIconSize,
                     Alignment::Start, Alignment::Start, hasIcon});
    ui.setPlacement(hit, {inset, 0, 214 - inset, height, Alignment::Start,
                          Alignment::Start, dm});
    ui.setButtonEnabled(sheetButton, dm);
    rosterY += height;
  }
  ui.setContainerSize(v.roster, 232, rosterY);

  const auto *messages = ui.container(v.messages);
  const bool atBottom = messages->scrollY >= messages->scrollMaxY - 2;
  bool newHistory = v.visibleChatRows != s.chat().size();
  v.visibleChatRows = s.chat().size();
  // Containers have 32 child slots. Group rows so the complete bounded history
  // can scroll while each entry has its own text color.
  for (size_t i = v.chatRows.size(); i < s.chat().size(); ++i) {
    if (i % INNER_BUFFER_SIZE == 0) {
      auto group = ui.createContainer(v.chatWidth - 24, 0);
      if (!ui.addInnerContainer(v.messages, group, {0, 0, v.chatWidth - 24, 0}))
        return;
      v.chatGroups.push_back(group);
    }
    auto label = ui.createLabel("");
    ui.setLabelStyle(label, v.chatMessageStyle);
    ui.setLabelFontAtlas(label, v.chatFontAtlas);
    auto placed = ui.addLabel(v.chatGroups.back(), label, Layer::Inner,
                              {0, 0, v.chatWidth - 40, 24});
    if (!placed)
      return;
    v.chatRows.push_back({label, placed.value});
  }
  float groupY = 0;
  const auto &chatTextMeasure = measureChat ? measureChat : measure;
  for (size_t groupIndex = 0; groupIndex < v.chatGroups.size(); ++groupIndex) {
    float rowY = 0;
    const auto start = groupIndex * INNER_BUFFER_SIZE;
    const auto end = std::min(start + INNER_BUFFER_SIZE, v.chatRows.size());
    for (size_t i = start; i < end; ++i) {
      const auto row = v.chatRows[i];
      const bool visible = i < s.chat().size();
      ui.setVisible(row.element, visible);
      if (!visible)
        continue;
      const auto &message = s.chat()[i];
      const bool roll = message.kind == vtt::ChatKind::Roll;
      const auto style = roll ? v.chatRollStyle
                         : message.kind == vtt::ChatKind::System
                             ? v.chatLogStyle
                             : v.chatMessageStyle;
      if (ui.label(row.label)->style != style)
        ui.setLabelStyle(row.label, style);
      updateLabelColor(ui, row.label,
                       message.kind == vtt::ChatKind::Player
                           ? playerColor(message.sender)
                           : ui.style(style)->text);
      const auto text =
          wrap(std::string(message.sender.name.view()) + (roll ? " " : ": ") +
                   std::string(message.text.view()),
               v.chatWidth - 50, chatTextMeasure);
      newHistory |= ui.label(row.label)->text != text;
      updateLabel(ui, row.label, text);
      const float height = std::max(18.f, textHeight(text, chatTextMeasure) - 8.f);
      ui.setPlacement(row.element, {0, rowY, v.chatWidth - 40, height});
      rowY += height;
    }
    const auto group = v.chatGroups[groupIndex];
    ui.setContainerSize(group, v.chatWidth - 24, rowY);
    ui.setPlacement(ui.container(group)->placement,
                    {0, groupY, v.chatWidth - 24, rowY, Alignment::Start,
                     Alignment::Start, start < s.chat().size()});
    groupY += rowY;
  }
  ui.update();
  if (newHistory && atBottom)
    ui.setScroll(v.messages, 0, std::numeric_limits<float>::max());
}
vtt::Bounds scenePreviewBounds(float width, float height) {
  return {312, 190, std::max(1.f, width - 328), std::max(1.f, height - 206)};
}

bool diceBarAction(UIContext &ui, Views &v, const UIEvent &event) {
  if (event.type != UIEventType::Click || event.actionId < SelectD4 ||
      event.actionId > SelectD20) return false;
  if (ui.activeView() == v.game && !v.exitModalOpen && !v.pdfPageModalOpen &&
      !v.entityModalOpen && !v.itemModalOpen && v.diceBarEnabled) {
    v.diceSelection.adjust(event.actionId - SelectD4, 1);
    updateDiceBar(ui, v);
  }
  return true;
}

bool diceBarPointer(UIContext &ui, Views &v, const SDL_Event &event) {
  if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST ||
      event.type == SDL_EVENT_WINDOW_MOUSE_LEAVE) v.diceRightPressed = {};
  if ((event.type != SDL_EVENT_MOUSE_BUTTON_DOWN &&
       event.type != SDL_EVENT_MOUSE_BUTTON_UP) ||
      event.button.button != SDL_BUTTON_RIGHT) return false;
  const auto previous = v.diceRightPressed;
  v.diceRightPressed = {};
  if (ui.activeView() != v.game || v.exitModalOpen || v.pdfPageModalOpen ||
      !v.diceBarEnabled)
    return false;
  const auto hit = ui.hitTest(event.button.x, event.button.y);
  for (size_t i = 0; i < v.diceButtons.size(); ++i) {
    const auto *button = ui.button(v.diceButtons[i]);
    if (!button->enabled || hit != button->placement) continue;
    if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
      v.diceRightPressed = hit;
    } else if (hit == previous) {
      v.diceSelection.adjust(i, -1);
      updateDiceBar(ui, v);
    }
    return true;
  }
  return previous.valid();
}

void resetDiceBar(UIContext &ui, Views &v) {
  v.diceSelection.clear();
  v.diceRightPressed = {};
  updateDiceBar(ui, v);
}

void selectRequestedDice(UIContext &ui, Views &v) {
  resetDiceBar(ui, v);
  v.diceSelection.adjust(vtt::AnimatedDiceSides.size() - 1, 1);
  updateDiceBar(ui, v);
}

void showSceneModal(UIContext &ui, Views &v, bool show) {
  v.sceneModalOpen = show;
  ui.setEnabled(ui.container(v.editorWorkspace)->placement, !show);
  ui.setVisible(ui.container(v.sceneModal)->placement, show);
  ui.update();
}
bool rosterTokenAction(UIContext &ui, Views &v, vtt::Session &s,
                       const UIEvent &event) {
  if (ui.activeView() != v.game || !s.inCampaign() || v.exitModalOpen ||
      v.pdfPageModalOpen)
    return false;
  if (event.type == UIEventType::ContextMenuSelected &&
      (event.actionId == SelectRosterToken || event.actionId == SelectDmIcon)) {
    if (v.rosterTokenContextPlayer == s.playerId() &&
        event.contextId <= UINT32_MAX &&
        std::find(v.rosterMenuTokens.begin(), v.rosterMenuTokens.end(),
                  uint32_t(event.contextId)) != v.rosterMenuTokens.end()) {
      if (event.actionId == SelectDmIcon && s.mode() == vtt::Mode::DM &&
          event.contextId < vtt::DmPortraits.size())
        s.selectDmIcon(uint8_t(event.contextId));
      else if (event.actionId == SelectRosterToken &&
               s.mode() == vtt::Mode::Player)
        s.selectRosterToken(uint32_t(event.contextId));
    }
    v.rosterTokenContextPlayer.reset();
    v.rosterMenuTokens.clear();
    return true;
  }
  if (event.type != UIEventType::Click || event.actionId != OpenRosterTokens)
    return false;
  for (size_t i = 0; i < v.rosterTokenButtons.size() && i < s.players().size();
       ++i) {
    if (event.source !=
            componentRef(ComponentType::Button, v.rosterTokenButtons[i]) ||
        i >= v.rosterPlayerIds.size() ||
        s.players()[i].id != v.rosterPlayerIds[i] ||
        s.players()[i].id != s.playerId())
      continue;
    const auto &player = s.players()[i];
    std::vector<ContextMenuItem> items;
    std::vector<uint32_t> ids;
    if (player.id == 0 && s.mode() == vtt::Mode::DM) {
      constexpr std::array names{"Idle", "Thinking", "Eyes closed", "Smiling",
                                 "Talking", "Laughing", "Laughing hard", "Angry"};
      for (uint32_t index = 0; index < v.dmResources.size(); ++index) {
        if (!v.dmResources[index].valid()) continue;
        items.push_back({(s.dmIcon() == index ? "* " : "") +
                             std::string(names[index]),
                         SelectDmIcon, true, {}, index, v.dmResources[index]});
        ids.push_back(index);
      }
    } else {
      constexpr std::array names{"Human", "Red Elf", "Dwarf", "Silver Elf"};
      const auto *displayed = vtt::rosterToken(s.entities(), player.name.view());
      for (const auto &token : s.entities())
        if (vtt::tokenOwnedBy(token, player.name.view())) {
          const auto scene = std::find_if(
              s.scenes().begin(), s.scenes().end(),
              [&](const auto &scene) { return scene.id == token.scene; });
          std::string text =
              (displayed && displayed->id == token.id ? "* " : "") +
              std::string(token.name.empty() ? std::string_view(names[token.portrait]) : vtt::entityName(token)) + " #" +
              std::to_string(token.id);
          if (scene != s.scenes().end())
            text += " - " + scene->name;
          items.push_back({std::move(text),
                           SelectRosterToken,
                           true,
                           {},
                           token.id,
                           v.tokenResources[token.portrait]});
          ids.push_back(token.id);
        }
    }
    const auto source =
        componentRef(ComponentType::Button, v.rosterTokenButtons[i]);
    const auto rect =
        ui.element(ui.button(v.rosterTokenButtons[i])->placement)->rect;
    if (ui.openContextMenu(rect.x, rect.y + rect.h, std::move(items), source,
                           player.id, {.width = 320})) {
      v.rosterContextPlayer.reset();
      v.rosterTokenContextPlayer = player.id;
      v.rosterMenuTokens = std::move(ids);
    }
    break;
  }
  return true;
}
bool rosterContextPointer(UIContext &ui, Views &v, const vtt::Session &s,
                          const SDL_Event &event) {
  if (event.type != SDL_EVENT_MOUSE_BUTTON_DOWN ||
      event.button.button != SDL_BUTTON_RIGHT || ui.contextMenuOpen() ||
      ui.activeView() != v.game || s.mode() != vtt::Mode::DM ||
      v.exitModalOpen || v.pdfPageModalOpen)
    return false;
  const auto *hit = ui.element(ui.hitTest(event.button.x, event.button.y));
  if (!hit)
    return false;
  const auto source = hit->component;
  for (size_t i = 0; i < v.rosterSheetButtons.size() && i < s.players().size();
       ++i) {
    if (source !=
            componentRef(ComponentType::Button, v.rosterSheetButtons[i]) ||
        i >= v.rosterPlayerIds.size() ||
        v.rosterPlayerIds[i] != s.players()[i].id)
      continue;
    const auto &player = s.players()[i];
    const bool sheet = !s.syncingAssets() &&
                       vtt::findCharacter(s.characters(), player.name.view());
    const bool hosting = s.connection() == vtt::Connection::Hosting;
    if (!ui.openContextMenu(
            event.button.x, event.button.y,
            {{"Open character sheet", OpenPlayerCharacterSheet, sheet},
             {"Kick player", KickPlayer, hosting && player.id != 0}},
            source, player.id, {.width = 260, .rowHeight = 34}))
      return false;
    v.rosterContextPlayer = player.id;
    v.rosterTokenContextPlayer.reset();
    v.rosterMenuTokens.clear();
    v.rosterContextSheetAvailable = sheet;
    v.rosterContextHosting = hosting;
    v.diceRightPressed = {};
    return true;
  }
  return false;
}
void showExitModal(UIContext &ui, Views &v, bool show, ExitIntent intent) {
  if (show) ui.closeContextMenu();
  v.exitModalOpen = show;
  v.exitIntent = show ? intent : ExitIntent::CloseApplication;
  if (show) {
    const bool endSession = intent == ExitIntent::EndSession;
    ui.setVisible(ui.label(v.exitTitle)->placement, !endSession);
    ui.setVisible(ui.label(v.exitMessage)->placement, !endSession);
    ui.setVisible(ui.label(v.endSessionTitle)->placement, endSession);
    ui.setVisible(ui.label(v.endSessionMessage)->placement, endSession);
  }
  if (show)
    v.diceRightPressed = {};
  ui.setEnabled(ui.container(v.gameWorkspace)->placement,
                !show && !v.pdfPageModalOpen && !v.entityModalOpen &&
                    !v.itemModalOpen);
  ui.setVisible(ui.container(v.exitModal)->placement, show);
  ui.update();
}
void showGamePanel(UIContext &ui, Views &v, GamePanel panel, bool show) {
  if (panel == GamePanel::Library) {
    showSideWindow(ui, v, SideWindow::Library, show);
    ui.update();
    return;
  }
  const bool players = panel == GamePanel::Players;
  ui.setVisible(ui.container(players ? v.online : v.commands)->placement, show);
  ui.setVisible(ui.button(players ? v.reopenOnline : v.reopenCommands)->placement,
                 !show);
  layoutRightPanels(ui, v);
  ui.update();
}

void refreshScenes(UIContext &ui, Views &v, std::span<const vtt::Scene> scenes,
                   uint32_t selected, std::string_view error,
                   MeasureText measure) {
  bool rebuild = scenes.size() != v.sceneRows.size();
  for (size_t i = 0; !rebuild && i < scenes.size(); ++i)
    rebuild = v.sceneRows[i].id != scenes[i].id ||
              v.sceneRows[i].name != scenes[i].name;
  if (rebuild) {
    const auto height = ui.container(v.sceneList)->height;
    ui.destroyContainer(v.sceneList);
    v.sceneList = ui.createContainer(256, height);
    ui.addInnerContainer(v.sceneSidebar, v.sceneList, {12, 60, 256, height});
    ui.setScrollable(v.sceneList, true);
    ui.setHitBackground(v.sceneList, true);
    ui.setScrollbarStyles(v.sceneList, v.sceneScrollTrack, v.sceneScrollThumb);
    v.sceneRows.clear();
    ContainerId group;
    float y = 0, rowY = 0;
    for (size_t i = 0; i < scenes.size(); ++i) {
      if (i % INNER_BUFFER_SIZE == 0) {
        if (i) {
          ui.setContainerSize(group, 240, rowY);
          y += rowY;
        }
        group = ui.createContainer(240, 0);
        ui.addInnerContainer(v.sceneList, group, {0, y, 240, 0});
        rowY = 0;
      }
      const auto text = singleLine(scenes[i].name, 214, measure);
      const float rowHeight = 44;
      auto button = ui.createButton(text, SelectScene);
      ui.setButtonStyle(button, v.sceneButtonStyle);
      ui.addHint(button, scenes[i].name);
      ui.addButton(group, button, Layer::Inner, {0, rowY, 238, rowHeight});
      v.sceneRows.push_back({scenes[i].id, scenes[i].name, button});
      rowY += rowHeight + 6;
    }
    if (!scenes.empty())
      ui.setContainerSize(group, 240, rowY);
    else {
      auto label = ui.createLabel("No scenes yet.");
      ui.setLabelStyle(label, v.chatMessageStyle);
      ui.addLabel(v.sceneList, label, Layer::Inner, {4, 4, 230, 28});
      auto hint = ui.createLabel("Use + to add a scene.");
      ui.setLabelStyle(hint, v.chatMessageStyle);
      ui.addLabel(v.sceneList, hint, Layer::Inner, {4, 34, 230, 28});
    }
  }
  auto chosen =
      std::find_if(scenes.begin(), scenes.end(),
                   [selected](const auto &s) { return s.id == selected; });
  updateLabel(ui, v.selectedSceneName,
              singleLine(chosen == scenes.end() ? "Select a scene to preview"
                                                : chosen->name + (chosen->mainScene ? " (Main scene)" : ""),
                         v.editorWidth - 340, measure));
  ui.addHint(v.selectedSceneName, chosen == scenes.end() ? "" : chosen->name);
  updateLabel(ui, v.sceneError, wrap(error, v.editorWidth - 340, measure));
  const bool selectedScene = chosen != scenes.end();
  const bool gridless = selectedScene && chosen->gridless;
  const bool canLight = selectedScene && chosen->allowsTokens();
  ui.setButtonEnabled(v.addWall, canLight && chosen->lighting.walls.size() < vtt::MaxSceneWalls);
  ui.setButtonEnabled(v.addLight, canLight && chosen->lighting.lights.size() < vtt::MaxSceneLights);
  ui.setEnabled(ui.input(v.tileSize)->placement, selectedScene && !gridless);
  ui.setEnabled(ui.input(v.tileDistance)->placement, selectedScene && !gridless);
  ui.setEnabled(ui.combo(v.tileDistanceUnit)->placement, selectedScene && !gridless);
  ui.setCheckboxChecked(v.sceneGridless, gridless);
  ui.setCheckboxEnabled(v.sceneGridless, selectedScene);
  ui.setButtonEnabled(v.mainScene, selectedScene && !chosen->mainScene);
  updateLabel(ui, v.tileHint, gridless ? "No grid or tokens." : "Square tiles only.");
  updateLabel(ui, v.tileSizeHint, gridless ? "" : "Size must be greater than 0.");
  for (const auto &row : v.sceneRows)
    ui.setButtonStyle(row.button, row.id == selected ? v.selectedSceneStyle
                                                     : v.sceneButtonStyle);
  ui.update();
}
} // namespace app_ui
