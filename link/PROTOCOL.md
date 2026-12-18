# Live link protocol, version 1

The live link sends the character from the Kinetik editor to a running game while it is edited.
Kinetik is the server; games connect to it. Any game or engine can take part: the protocol is plain
TCP with one JSON object per line, and the character arrives in the files Spine runtimes load.

Ready-made clients (MIT) are in [clients](clients):

| Client | File | What it does |
|---|---|---|
| C++ | `clients/cpp/live_link_client.h` | one header (needs nlohmann/json); callbacks, `writeSnapshot` writes the files |
| Godot 4 | `clients/godot/addons/live_link` | node with signals; writes the files and reloads a spine-godot `SpineSprite` |
| Unity | `clients/unity/LiveLinkClient.cs` | component with events; writes the files and reloads a spine-unity `SkeletonAnimation` |

## Connection

- In Kinetik: click "Live link off" in the status bar, tick "Send my edits to running games".
- Kinetik listens on port **7531** (changeable in the same popup), on `127.0.0.1` only. Games on
  other computers can connect only after the artist ticks "Allow games on other computers".
- Messages are UTF-8 JSON objects, one per line, each ending in `\n`. Every message has a `type`.
  Unknown types and unknown fields are skipped, so newer versions can add them.
- Kinetik keeps no state per game except its name; a game may connect and leave at any time.

## Kinetik to game

On connect, Kinetik sends `hello`, then the latest `snapshot` and `playback` if it has them.

`hello`: who is talking.

```json
{"type":"hello","protocol":1,"name":"Kinetik"}
```

`changed`: the character changed; a `snapshot` follows right after. Sent once edits rest for a
quarter of a second, so dragging a bone does not flood the game.

```json
{"type":"changed","revision":42}
```

`snapshot`: the whole character, exactly what the "Spine JSON + texture atlas" export writes.
`skeleton` is the Spine JSON as a string, `atlas` the Spine atlas text, and `pages` the atlas
images as base64 PNG. Write them as `<name>.json`, `<name>.atlas` and each page's `name` to load
them with any Spine runtime.

```json
{"type":"snapshot","revision":42,"name":"player","skeleton":"{...}","atlas":"player.png\nsize: ...",
 "pages":[{"name":"player.png","png":"iVBORw0..."}]}
```

`playback`: what the editor shows, sent whenever it changes, to scrub the game along. `animation`
is empty for the setup pose; `seconds` is the frame's time in the animation.

```json
{"type":"playback","animation":"walk","frame":3,"seconds":0.25,"playing":false}
```

## Game to Kinetik

`hello`: optional; the name shows in Kinetik's list of connected games.

```json
{"type":"hello","protocol":1,"name":"My game"}
```

`play`: show and play an animation in the editor, for example the one the game just started.

```json
{"type":"play","animation":"jump"}
```

Lines a game sends are limited to 64 KiB.

## Versions

`protocol` in `hello` is raised only when a message changes meaning. A client should still work
with a higher version and skip what it does not know.
