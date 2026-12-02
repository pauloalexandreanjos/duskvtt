# Roll requests

While hosting, the GM can click **Request Roll** in DM Commands. Choose
Initiative, Perception, or an attribute defined in any campaign character sheet.
The scrollable roster excludes the GM. Check recipients and click **Send**, or
use **Send All** to request a roll from everyone currently online. Closing the
window or pressing Escape sends nothing. The window opens in the shared left
[sidebar area](sidebar_windows.md). Drag its header to detach it, or use the
arrow beside Close to return it. The board remains usable while it is open.

Recipients see white, centered **Roll for / <attribute>** text using the same
96px font atlas as dice results. Their dice bar is replaced with exactly **1D20**.
The prompt stays until they successfully roll through the dice bar, then fades
over 0.8 seconds. The existing dice-bar reset after rolling still applies.
Other players' rolls and rolls submitted through chat do not dismiss the prompt.
A replacement request restores full opacity and selects 1D20 again.

**Cancel Rolls** in DM Commands immediately clears outstanding prompts for all
online players. It leaves their dice selections unchanged. Requests are transient:
they are cleared on disconnect, are not saved to campaign files, and are not
replayed to players who join later. Roll requests do not apply attribute modifiers
to dice results automatically.

The host alone sends reliable event `VTT_ROLL_REQUEST` (27): a nonzero `u64`
revision, a `u8` presence flag, then a length-prefixed UTF-8 label (up to 64 bytes)
when present. An absent label cancels a request. Sharing one event type preserves
request/cancel ordering through the typed queues; older revisions are ignored.
The server does not register this event as a client command. Recipient IDs are
validated against the live roster before sending. No dependency changes are
required.
