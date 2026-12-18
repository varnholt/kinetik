@tool
extends EditorPlugin


func _enter_tree() -> void:
	add_custom_type("LiveLink", "Node", preload("live_link.gd"), null)


func _exit_tree() -> void:
	remove_custom_type("LiveLink")
