# Live link client for Godot 4: receives the character from the Kinetik editor while it is edited.
# Copy addons/live_link into the project and enable "Live link" under Project Settings > Plugins.
# Add a LiveLink node, point `sprite` at a SpineSprite (spine-godot) to reload it after every edit,
# or connect to the signals. Protocol: link/PROTOCOL.md in the Kinetik repository.
# MIT License, Copyright (c) 2026 the Kinetik authors.
class_name LiveLink
extends Node

const PROTOCOL_VERSION := 1

## The files of each snapshot are written here (<name>.json, <name>.atlas, pages).
signal snapshot_received(folder: String, skeleton_name: String)
## The animation the editor shows; `seconds` is the frame's time in it.
signal playback_changed(animation: String, frame: int, seconds: float, is_playing: bool)

@export var host := "127.0.0.1"
@export var port := 7531
@export var folder := "user://live_link"
## Optional: a SpineSprite that gets the new character after every edit.
@export var sprite: Node
## Optional: the SpineSprite also plays the animation the editor shows.
@export var follow_editor := true
@export var retry_seconds := 2.0

var _peer := StreamPeerTCP.new()
var _incoming := PackedByteArray()
var _was_connected := false
var _retry_left := 0.0


func _ready() -> void:
	_peer.connect_to_host(host, port)


func _process(delta: float) -> void:
	_peer.poll()
	var status := _peer.get_status()
	if status == StreamPeerTCP.STATUS_CONNECTED:
		if not _was_connected:
			_was_connected = true
			_send({"type": "hello", "protocol": PROTOCOL_VERSION, "name": ProjectSettings.get_setting("application/config/name", "Godot game")})
		_receive()
	elif status == StreamPeerTCP.STATUS_NONE or status == StreamPeerTCP.STATUS_ERROR:
		_was_connected = false
		_retry_left -= delta
		if _retry_left <= 0.0:
			_retry_left = retry_seconds
			_peer = StreamPeerTCP.new()
			_peer.connect_to_host(host, port)


## Asks the editor to show and play an animation.
func request_play(animation: String) -> void:
	_send({"type": "play", "animation": animation})


func _send(message: Dictionary) -> void:
	if _peer.get_status() == StreamPeerTCP.STATUS_CONNECTED:
		_peer.put_data((JSON.stringify(message) + "\n").to_utf8_buffer())


func _receive() -> void:
	var available := _peer.get_available_bytes()
	if available > 0:
		var result := _peer.get_data(available)
		if result[0] == OK:
			_incoming.append_array(result[1])
	var end := _incoming.find(10)  # newline
	while end >= 0:
		var line := _incoming.slice(0, end).get_string_from_utf8()
		_incoming = _incoming.slice(end + 1)
		var message = JSON.parse_string(line)
		if message is Dictionary:
			_handle(message)
		end = _incoming.find(10)


func _handle(message: Dictionary) -> void:
	match message.get("type", ""):
		"snapshot":
			_write_snapshot(message)
		"playback":
			var animation: String = message.get("animation", "")
			var is_playing: bool = message.get("playing", false)
			playback_changed.emit(animation, int(message.get("frame", 0)), float(message.get("seconds", 0.0)), is_playing)
			if follow_editor:
				_show_animation(animation, float(message.get("seconds", 0.0)), is_playing)


func _write_snapshot(message: Dictionary) -> void:
	DirAccess.make_dir_recursive_absolute(folder)
	var skeleton_name: String = message.get("name", "skeleton")
	for page in message.get("pages", []):
		var file := FileAccess.open(folder.path_join(page.get("name", "")), FileAccess.WRITE)
		file.store_buffer(Marshalls.base64_to_raw(page.get("png", "")))
	_write_text(skeleton_name + ".atlas", message.get("atlas", ""))
	_write_text(skeleton_name + ".json", message.get("skeleton", ""))
	_reload_sprite(skeleton_name)
	snapshot_received.emit(folder, skeleton_name)


func _write_text(file_name: String, text: String) -> void:
	var file := FileAccess.open(folder.path_join(file_name), FileAccess.WRITE)
	file.store_string(text)


# spine-godot's runtime loading; skipped when the project does not have spine-godot.
func _reload_sprite(skeleton_name: String) -> void:
	if sprite == null or not ClassDB.class_exists("SpineSkeletonDataResource"):
		return
	var atlas = ClassDB.instantiate("SpineAtlasResource")
	atlas.load_from_atlas_file(folder.path_join(skeleton_name + ".atlas"))
	var skeleton_file = ClassDB.instantiate("SpineSkeletonFileResource")
	skeleton_file.load_from_file(folder.path_join(skeleton_name + ".json"))
	var data = ClassDB.instantiate("SpineSkeletonDataResource")
	data.atlas_res = atlas
	data.skeleton_file_res = skeleton_file
	sprite.skeleton_data_res = data


func _show_animation(animation: String, seconds: float, is_playing: bool) -> void:
	if sprite == null or animation.is_empty() or not sprite.has_method("get_animation_state"):
		return
	var state = sprite.get_animation_state()
	var entry = state.get_current(0)
	if entry == null or entry.get_animation().get_name() != animation:
		entry = state.set_animation(animation, true, 0)
	entry.set_track_time(seconds)
	entry.set_time_scale(1.0 if is_playing else 0.0)
