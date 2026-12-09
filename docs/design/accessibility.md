# Keyboard and accessibility foundation

## Keyboard behavior

- Focus order follows the order in which enabled, visible interactive controls are submitted during a frame. Stable widget IDs preserve focus across frames; controls hidden by clipping or a popup input gate are excluded.
- Tab moves forward and Shift+Tab moves backward, wrapping at either end. Disabled controls are skipped.
- Enter and Space activate the focused control on key down. Text editors keep their editing keys; Tab moves focus, while Enter keeps its existing single-line or multiline meaning.
- A pointer press gives the control keyboard focus. Focus indicators remain part of each control's existing rendering.
- Popup contents participate after the popup's trigger and are isolated by the existing input gate. A closed popup contributes only its trigger.
- Sidebar items show keyboard focus. Up/Down and Home/End select visible items in the same navigation column; the selection is delivered on the requested follow-up frame.
- Keyboard activation is independent of pointer position and is consumed once per frame, so Enter opening a popup cannot also activate a child action.
- Opening a popup moves focus into its content. Tab traversal filters targets against the current popup geometry after deferred content is submitted; closing the popup restores its previous focus.
- Menu lists use Up/Down, Enter/Space, and Escape. Menubars also use Left/Right to change menus. Shift+F10 opens a context menu for the focused control inside its activation area.
- Popup focus ownership is separate from pointer highlighting. Mouse opening does not highlight the first row by default; keyboard navigation chooses its candidate, and subsequent pointer movement takes over the highlight. Closing preserves the return focus's input modality.

## Optional semantic tree

The keyboard focus list is not an accessibility tree and does not provide screen-reader support. A future semantic API should expose a read-only per-frame snapshot with stable widget IDs, explicit roles, accessible names, state, bounds, and parent-child relationships. Applications should be able to omit the snapshot when they do not need assistive technology.

Core widget semantics should remain platform-neutral and dependency-free. Windows UI Automation, macOS Accessibility, and Linux AT-SPI adapters belong in optional platform backends; they should consume the same semantic snapshot and dispatch actions back through stable widget IDs. Names must be supplied by control semantics or an explicit accessibility label, rather than guessed from rendered pixels. Native bridge support should be added only after the semantic snapshot contract is established.

## Text editing units

Editable text uses extended grapheme clusters as the unit for caret movement, selection, deletion, and clipboard slicing; the implementation stores valid codepoint-boundary offsets so existing layout backends can keep measuring text. The built-in dependency-free segmenter covers common combining marks, variation selectors, emoji modifiers and ZWJ sequences, regional-indicator pairs, Hangul composition, and common virama joins. It does not claim full conformance to every version of the Unicode grapheme-break property tables. UTF-8 byte offsets and Unicode scalar values remain implementation details. Text shaping, bidirectional visual navigation, and exact platform hit testing remain backend responsibilities and can be refined independently of the logical editing unit.
