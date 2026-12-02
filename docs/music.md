# Campaign music

Open **Music Player** in GM Commands, or double-click the music playback text
at the top-left as the GM. Double-clicking keeps an already open player visible
and restores a closed player to its sidebar or custom position.
Use **Import Music** to copy an MP3,
WAV, OGG, FLAC, M4A or AAC file into the campaign. Click a playlist entry to play
it. The sprite buttons offer previous, play/pause, stop and next; click the
progress bar to seek. The speaker button mutes/unmutes, and minus/plus change
campaign volume. These controls affect everyone in the session and are GM-only.

The playlist scrolls independently of the controls. The player container is
draggable and opens in the shared left [sidebar area](sidebar_windows.md).
Moving it preserves its custom position across closing and reopening; the arrow
beside Close returns it to the sidebar. Its close button hides it while playback
continues. A separate
now-playing label scrolls from right to left in a clipped area at the top-left
of the game view, including on player clients. The full name scrolls at 45 pixels
per second and re-enters from the right after its final glyph leaves the left.
The area narrows to avoid the scene controls and leaves room for the Commands
reopen button when needed. Pausing changes the label to **Paused**; stopping hides it.
The small music-note button to its left has the hint **Hide / Show**. It toggles
only this client's label and stays available while the label is hidden. The
default is Show; the choice survives campaign changes and application restarts
in the local `vtt.ini` file under `[music]`, `show_now_playing=true/false`.
Tracks advance automatically in filename order and stop at the end of the list.
Previous on the first track restarts it. Leaving a campaign stops its audio;
opening another character-sheet or scene-editing view keeps the music playing.

Opening the player reuses the current asset inventory when filenames, sizes and
modification times are unchanged. It does not re-read and hash every campaign
asset on each click. External file changes still refresh the playlist, and
imports and explicit asset refreshes retain full content verification.

Imports are stored under `assets/music/`, deduplicated by content, and given a
new filename when a different file already uses the same name. Files must be
regular, nonempty audio files up to 64 MiB with a finite duration up to 24 hours.
The existing campaign limit is 256 MiB across 1,024 assets. Sources are unchanged.
Imports use a staged copy verified by digest and replace no existing tracks.
The playlist is reconstructed from campaign assets when the campaign reopens;
playback starts stopped. Invalid files are excluded from the playlist.

Music uses the existing reliable campaign asset sync, including live imports.
The GM publishes the selected asset, playback state, position, duration and
volume. Joining clients catch up to the current position after their assets
are available. Sync uses local monotonic clocks and is approximate, rather than
sample-accurate across devices. Players cannot publish playback changes.

Music controls use the `play`, `pause`, `stop`, `previous`, `next`, `volume`, and
`mute` icons from `assets/vtt-components.png`, defined in
`assets/sprites/components.json` and registered in `assets/ui/vtt.json`.
The `music-control` button style uses the sheet's gold music control icons.
Its hover state shifts hue by 15 degrees, pressed state uses 1.5 brightness,
and disabled state sets saturation to zero. Playing shows Pause, pausing or
stopping shows Play, and muting swaps the speaker icon.

The 1024 × 1024 sheet also supplies `music-progress-track` (288 × 36 at 0,772),
`music-progress-background` (104 × 12 at 144,784), and `music-progress-fill`
(96 × 11 at 40,824). The empty background segment covers the artwork's sample
fill; the gold segment stretches across the inset interior and crops
continuously to match playback, including after resizing. Clicking the track
still seeks within the current song.

`app_ui::MusicPlayer::build(theme, parent)` accepts an optional parent
container (the game workspace by default). Its now-playing label lives in a
separate clipping container in the game workspace. Call `poll()` for state and
`update(elapsedSeconds)` each frame to animate the label independently of frame
rate. Track/status changes restart the scroll; volume changes preserve it.
Audio is owned by `app_audio::MusicAudio`, which decodes on
a worker into a stereo 48 kHz SDL3 audio stream, keeping roughly half a second
of PCM queued. Seeks and track changes discard old samples. The worker joins
before SDL/GPU shutdown; an audio device failure is displayed in the player.

This uses the existing FFmpeg libraries already required by DuskGPU. CMake
links the application's music code to libavformat, libavcodec, libavutil and
libswresample directly. No DuskUI or DuskGPU checkout changes are required.
