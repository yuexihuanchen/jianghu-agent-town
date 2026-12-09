extends Node

signal event_received(event: Dictionary)

const MAX_FRAME := 65536
var host := "127.0.0.1"

var port := 17860
var socket := StreamPeerTCP.new()
var buffer := PackedByteArray()
var profile_token := ""
var session_bound := false
var _request_in_flight := false


func close() -> void:
	socket.disconnect_from_host()
	buffer.clear()
	session_bound = false
	_request_in_flight = false


func open() -> bool:
	close()
	if socket.connect_to_host(host, port) != OK:
		return false
	var deadline := Time.get_ticks_msec() + 2200
	while Time.get_ticks_msec() < deadline:
		socket.poll()
		match socket.get_status():
			StreamPeerTCP.STATUS_CONNECTED:
				return true
			StreamPeerTCP.STATUS_NONE, StreamPeerTCP.STATUS_ERROR:
				break
		await get_tree().process_frame
	close()
	return false


func new_id() -> String:
	return Crypto.new().generate_random_bytes(16).hex_encode()


func bind_profile() -> Dictionary:
	if session_bound and socket.poll() == OK and socket.get_status() == StreamPeerTCP.STATUS_CONNECTED:
		return {"ok": true}
	if not await open():
		return {"ok": false, "error": "connection_lost"}
	var fields := {} if profile_token.is_empty() else {"token": profile_token}
	var answer := await request("guest", fields, new_id())
	if answer.get("ok") and answer.get("token") is String:
		profile_token = answer["token"]
		session_bound = true
	return answer


func request(op: String, fields: Dictionary, request_id: String) -> Dictionary:
	_request_in_flight = true
	var body := fields.duplicate()
	body["op"] = op
	body["id"] = request_id
	var payload := JSON.stringify(body).to_utf8_buffer()
	var writer := StreamPeerBuffer.new()
	writer.big_endian = true
	writer.put_u32(payload.size())
	writer.put_data(payload)
	var frame := writer.data_array
	var offset := 0
	var deadline := Time.get_ticks_msec() + (19000 if op in ["chat","life_chat"] else 4500)
	while Time.get_ticks_msec() < deadline:
		socket.poll()
		if socket.get_status() != StreamPeerTCP.STATUS_CONNECTED:
			break
		if offset < frame.size():
			var write_result := socket.put_partial_data(frame.slice(offset))
			if write_result[0] != OK:
				break
			offset += int(write_result[1])
		var available := mini(socket.get_available_bytes(), MAX_FRAME + 4 - buffer.size())
		if available > 0:
			var data := socket.get_partial_data(available)
			if data[0] != OK:
				break
			buffer.append_array(data[1])
		var protocol_error := false
		while buffer.size() >= 4:
			var length := int(buffer[0]) << 24 | int(buffer[1]) << 16 | int(buffer[2]) << 8 | int(buffer[3])
			if length < 1 or length > MAX_FRAME:
				protocol_error = true
				break
			if buffer.size() < length + 4:
				break
			var answer: Variant = JSON.parse_string(buffer.slice(4, length + 4).get_string_from_utf8())
			buffer = buffer.slice(length + 4)
			if answer is Dictionary and answer.has("event") and not answer.has("id"):
				event_received.emit(answer)
				continue
			if answer is Dictionary and answer.get("id") == request_id and answer.get("ok") is bool:
				_request_in_flight = false
				return answer
			protocol_error = true
			break
		if protocol_error:
			break
		await get_tree().process_frame
	close()
	return {"ok": false, "error": "connection_lost"}


func poll_events() -> void:
	if _request_in_flight or socket.get_status() != StreamPeerTCP.STATUS_CONNECTED:
		return
	socket.poll()
	if socket.get_status() != StreamPeerTCP.STATUS_CONNECTED:
		close()
		return
	var available := mini(socket.get_available_bytes(), MAX_FRAME + 4 - buffer.size())
	if available > 0:
		var data := socket.get_partial_data(available)
		if data[0] != OK:
			close()
			return
		buffer.append_array(data[1])
	while buffer.size() >= 4:
		var length := int(buffer[0]) << 24 | int(buffer[1]) << 16 | int(buffer[2]) << 8 | int(buffer[3])
		if length < 1 or length > MAX_FRAME:
			close()
			return
		if buffer.size() < length + 4:
			break
		var frame: Variant = JSON.parse_string(buffer.slice(4, length + 4).get_string_from_utf8())
		buffer = buffer.slice(length + 4)
		if frame is Dictionary and frame.has("event") and not frame.has("id"):
			event_received.emit(frame)
