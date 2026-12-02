#pragma once

#include "vtt_session.hpp"
#include "dice_selection.hpp"
#include "window_header.hpp"
#include <duskui/ui_json.hpp>
#include <functional>

namespace app_ui {
enum Action : uint32_t {
  ChooseDM = 1,
  ChoosePlayer,
  Cancel,
  NewCampaign,
  ContinueCampaign,
  StartServer,
  Login,
  SendChat,
  ZoomIn,
  ZoomOut,
  FitBoard,
  StopServer,
  OpenSceneCreator,
  CloseSceneCreator,
  AddScene,
  SelectScene,
  EditTileSize,
  ChooseSceneImage,
  CreateScene,
  CancelScene,
  FitScene,
  ChooseGameScene,
  ToggleSceneGridless,
  SetMainScene,
  ConfirmExit,
  CancelExit,
  CloseApplication,
  HidePlayers,
  ShowPlayers,
  HideCommands,
  ShowCommands,
  EndSession,
  Logout,
  SelectD4,
  SelectD6,
  SelectD8,
  SelectD10,
  SelectD12,
  SelectD20,
  RollSelectedDice,
  OpenLibrary,
  CloseLibrary,
  AddPdf,
  SelectLibraryPdf,
  ClosePdf,
  OpenPdfPageDialog,
  ConfirmPdfPage,
  CancelPdfPage,
  OpenCharacterBuilder,
  OpenCharacterSheet,
  CloseCharacterBuilder,
  SelectCharacterTemplate,
  ChooseCharacterPdf,
  SaveCharacterTemplate,
  AddCharacterText,
  AddCharacterCheckbox,
  SelectCharacterField,
  ApplyCharacterField,
  DeleteCharacterField,
  SelectCharacterAttribute,
  AddCharacterAttribute,
  DeleteCharacterAttribute,
  EditCharacterValue,
  CloseCharacterSheet,
  SaveCharacterValues,
  OpenPlayerCharacterSheet,
  KickPlayer,
  ToggleTokens,
  CloseTokens,
  RemoveTableToken,
  AssignTableToken,
  UnassignTableToken,
  OpenRosterTokens,
  SelectRosterToken,
  SelectDmIcon,
  ToggleMusic,
  CloseMusic,
  ImportMusic,
  SelectMusic,
  PlayPauseMusic,
  StopMusic,
  PreviousMusic,
  NextMusic,
  MuteMusic,
  MusicVolumeDown,
  MusicVolumeUp,
  ToggleNowPlaying,
  OpenRollRequest,
  CloseRollRequest,
  ChooseRequestedRoll,
  SelectRollRecipient,
  SendRollRequest,
  SendAllRollRequest,
  CancelRollRequests,
  EditTileDistance,
  CreateMeasureCircle,
  RemoveMeasureCircle,
  OpenCampaignAttributes,
  CloseCampaignAttributes,
  OpenCreateAttribute,
  CancelCreateAttribute,
  SelectCampaignAttribute,
  NewEntity,
  EditEntity,
  SaveEntity,
  CancelEntity,
  DeleteEntity,
  EntityDamage10,
  EntityDamage1,
  EntityHeal1,
  EntityHeal10,
  SelectEntityPortrait,
  ToggleTokenNames,
  ToggleTokenHealth,
  MeasureDistance,
  MeasureDistanceShared,
  ReturnWindowToSidebar,
  AddSceneWall,
  AddSceneLight,
  ToggleSceneLighting,
  SaveSceneLight,
  DeleteLightingSelection,
  CloseSceneLighting,
  SaveSceneWall,
  ToggleInventory,
  CloseInventory,
  NewItem,
  EditItem,
  SaveItem,
  CancelItem,
  SelectItemSprite,
  PickupItem,
  GiveItem,
  UnplaceItem,
  EditBoardItem,
  DeleteItem
};

struct TextRow {
  dusk::ui::LabelId label;
  dusk::ui::ElementId element;
};
struct SceneRow {
  uint32_t id;
  std::string name;
  dusk::ui::ButtonId button;
};

enum class ExitIntent { CloseApplication, EndSession };

enum class SideWindow : size_t {
  Library,
  Entities,
  Music,
  RollRequest,
  Inventory,
  Count
};
struct SideWindowState {
  dusk::ui::ContainerId panel;
  dusk::ui::ButtonId returnButton;
  dusk::ui::Placement lastPlacement;
  bool opened = false, custom = false, placed = false;
  float progress = 0;
};

struct Views {
  bool entityModalOpen = false;
  bool itemModalOpen = false;
  dusk::ui::ViewId welcome, dmSetup, playerLogin, game, sceneEditor;
  dusk::ui::InputId campaignName, dmName, port, name, address, chatInput;
  dusk::ui::ButtonId continueButton, startServer, stopServer, login;
  dusk::ui::ButtonId endSession, logout, characterBuilder, characterSheet;
  dusk::ui::ButtonId openLibrary, libraryClose;
  dusk::ui::ButtonId musicToggle;
  dusk::ui::ButtonId requestRoll, cancelRollRequests;
  dusk::ui::ButtonId addWall, addLight, toggleLighting;
  dusk::ui::ButtonId confirmExit, cancelExit;
  dusk::ui::ButtonId welcomeClose, dmSetupClose, loginClose, exitClose,
      newSceneClose;
  dusk::ui::ButtonId onlineClose, commandsClose, reopenOnline, reopenCommands;
  dusk::ui::ContainerId gameWorkspace, tabletopElements, exitModal, exitWindow;
  bool exitModalOpen = false;
  dusk::ui::ContainerId pdfPageModal;
  bool pdfPageModalOpen = false;
  ExitIntent exitIntent = ExitIntent::CloseApplication;
  dusk::ui::LabelId exitTitle, exitMessage, endSessionTitle, endSessionMessage;
  dusk::ui::ButtonId openSceneCreator, addScene, browseSceneImage, createScene,
      cancelScene, backFromScenes;
  dusk::ui::InputId sceneName, tileSize;
  dusk::ui::InputId tileDistance, newTileDistance;
  dusk::ui::ComboId tileDistanceUnit, newTileDistanceUnit;
  dusk::ui::CheckboxId sceneGridless, newSceneGridless, newSceneMain;
  dusk::ui::ButtonId mainScene;
  dusk::ui::LabelId tileHint, tileSizeHint;
  dusk::ui::ContainerId editorWorkspace, sceneSidebar, sceneList, sceneModal;
  dusk::ui::LabelId selectedSceneName, sceneToolHint, sceneError, sceneImageName,
      sceneModalError;
  dusk::ui::StyleId sceneButtonStyle, selectedSceneStyle, sceneScrollTrack,
      sceneScrollThumb;
  std::vector<SceneRow> sceneRows;
  bool sceneModalOpen = false;
  float editorWidth = 1280;
  dusk::ui::ComboId scene;
  dusk::ui::ContainerId sceneNamePanel;
  dusk::ui::LabelId currentSceneName;
  dusk::ui::ButtonId zoomIn, zoomOut, fitBoard;
  std::vector<uint32_t> gameSceneIds;
  std::vector<std::string> gameSceneNames;
  dusk::ui::ContainerId chat, messages, online, roster, library, commands, zoomControls;
  std::array<SideWindowState, size_t(SideWindow::Count)> sideWindows{};
  dusk::ui::ContainerId diceBar;
  std::array<dusk::ui::ButtonId, vtt::AnimatedDiceSides.size()> diceButtons{};
  std::array<dusk::ui::LabelId, vtt::AnimatedDiceSides.size()> diceCountLabels{};
  dusk::ui::ButtonId rollDice;
  dusk::ui::ElementId diceRightPressed{};
  vtt::DiceSelection diceSelection;
  bool diceBarEnabled = true;
  dusk::ui::LabelId dmError, loginError, gameError, status,
      commandTitle;
  dusk::ui::ElementId chatInputElement, sendElement, messagesElement;
  dusk::ui::StyleId chatMessageStyle, chatLogStyle, chatRollStyle;
  dusk::FontAtlasId chatFontAtlas = dusk::INVALID_FONT_ATLAS;
  dusk::FontAtlasId rosterFontAtlas = dusk::INVALID_FONT_ATLAS;
  dusk::ui::StyleId rosterLabelStyle;
  std::vector<dusk::ui::ContainerId> chatGroups;
  std::vector<TextRow> chatRows, rosterRows;
  std::vector<dusk::ui::ButtonId> rosterSheetButtons;
  std::vector<dusk::ui::ContainerId> rosterGroups;
  std::vector<dusk::ui::ButtonId> rosterTokenButtons;
  dusk::ui::ResourceId defaultRosterIcon;
  std::array<dusk::ui::ResourceId, vtt::TokenPortraits.size()> tokenResources{};
  std::array<dusk::ui::ResourceId, vtt::DmPortraits.size()> dmResources{};
  std::optional<uint64_t> rosterTokenContextPlayer;
  std::vector<uint32_t> rosterMenuTokens;
  std::vector<std::string> rosterPlayerNames;
  std::vector<uint64_t> rosterPlayerIds;
  std::optional<uint64_t> rosterContextPlayer;
  bool rosterContextSheetAvailable = false, rosterContextHosting = false;
  dusk::ui::StyleId rosterButtonStyle;
  size_t visibleChatRows = 0;
  float chatWidth = 440, chatHeight = 220;
  float onlineAutoHeight = 0; // Initialized from the roster's actual size in build().
  float commandsAutoHeight = 236;
};

bool registerSideWindow(dusk::ui::UIContext &, Views &,
                        const dusk::ui::JsonDocument &, SideWindow,
                        dusk::ui::ContainerId);
const SideWindowState &sideWindow(const Views &, SideWindow);
void showSideWindow(dusk::ui::UIContext &, Views &, SideWindow, bool show,
                    bool immediate = false);
void updateSideWindow(dusk::ui::UIContext &, Views &, SideWindow, float seconds = 0);
void layoutSideWindows(dusk::ui::UIContext &, Views &);
bool sideWindowAction(dusk::ui::UIContext &, Views &, const dusk::ui::UIEvent &);

using MeasureText = std::function<dusk::Size(std::string_view)>;
dusk::ui::Placement commandButtonPlacement(size_t index);
bool build(dusk::ui::UIContext &ui, const dusk::ui::JsonDocument &theme,
           Views &views,
           dusk::FontAtlasId chatFontAtlas = dusk::INVALID_FONT_ATLAS,
           dusk::FontAtlasId rosterFontAtlas = dusk::INVALID_FONT_ATLAS);
void resize(dusk::ui::UIContext &ui, Views &views, float width, float height);
void refresh(dusk::ui::UIContext &ui, Views &views, const vtt::Session &session,
             MeasureText measure = {}, MeasureText measureChat = {},
             MeasureText measureRoster = {});
void refreshScenes(dusk::ui::UIContext &ui, Views &views,
                   std::span<const vtt::Scene> scenes, uint32_t selected,
                   std::string_view error = {}, MeasureText measure = {});
void showSceneModal(dusk::ui::UIContext &ui, Views &views, bool show);
bool diceBarAction(dusk::ui::UIContext &ui, Views &views,
                    const dusk::ui::UIEvent &event);
bool diceBarPointer(dusk::ui::UIContext &ui, Views &views, const SDL_Event &event);
bool rosterContextPointer(dusk::ui::UIContext &ui, Views &views,
                          const vtt::Session &session, const SDL_Event &event);
void resetDiceBar(dusk::ui::UIContext &ui, Views &views);
void selectRequestedDice(dusk::ui::UIContext &ui, Views &views);
void showExitModal(dusk::ui::UIContext &ui, Views &views, bool show,
                   ExitIntent intent = ExitIntent::CloseApplication);
enum class GamePanel { Players, Commands, Library };
void showGamePanel(dusk::ui::UIContext &ui, Views &views, GamePanel panel,
                   bool show);
vtt::Bounds scenePreviewBounds(float width, float height);
bool rosterTokenAction(dusk::ui::UIContext &, Views &, vtt::Session &,
                       const dusk::ui::UIEvent &);
} // namespace app_ui
