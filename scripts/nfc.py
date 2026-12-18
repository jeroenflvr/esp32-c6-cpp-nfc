#!/usr/bin/env python3
"""Send NDEF commands to the XIAO ESP32-C6 over USB serial."""

import argparse
import json
import sys

import serial

MAX_NDEF = 142


def parse_hex(value, size=None):
    if len(value) % 2 or any(c not in "0123456789abcdefABCDEF" for c in value):
        raise ValueError("expected an even number of hexadecimal digits")
    data = bytes.fromhex(value)
    if size is not None and len(data) != size:
        raise ValueError(f"expected {size} bytes")
    return data


def text_ndef(text):
    payload = b"\x02en" + text.encode("utf-8")
    if len(payload) + 4 > MAX_NDEF:
        raise ValueError("NDEF message exceeds 142 bytes")
    return b"\xd1\x01" + bytes([len(payload)]) + b"T" + payload


URI_PREFIXES = (
    "", "http://www.", "https://www.", "http://", "https://", "tel:", "mailto:",
    "ftp://anonymous:anonymous@", "ftp://ftp.", "ftps://", "sftp://", "smb://",
    "nfs://", "ftp://", "dav://", "news:", "telnet://", "imap:", "rtsp://", "urn:",
    "pop:", "sip:", "sips:", "tftp:", "btspp://", "btl2cap://", "btgoep://",
    "tcpobex://", "irdaobex://", "file://", "urn:epc:id:", "urn:epc:tag:",
    "urn:epc:pat:", "urn:epc:raw:", "urn:epc:", "urn:nfc:",
)


def uri_ndef(uri):
    if not uri:
        raise ValueError("URI is empty")
    code = max(range(len(URI_PREFIXES)),
               key=lambda i: len(URI_PREFIXES[i]) if uri.startswith(URI_PREFIXES[i]) else -1)
    payload = bytes([code]) + uri[len(URI_PREFIXES[code]):].encode("utf-8")
    if len(payload) + 4 > MAX_NDEF:
        raise ValueError("NDEF message exceeds 142 bytes")
    return b"\xd1\x01" + bytes([len(payload)]) + b"U" + payload


def ndef_records(message):
    """Return (TNF, type, payload) for every record in an NDEF message."""
    records = []
    pos = 0
    try:
        while pos < len(message):
            header = message[pos]
            if header & 0x20:
                raise RuntimeError("chunked NDEF records are not supported")
            type_length = message[pos + 1]
            pos += 2
            if header & 0x10:
                payload_length = message[pos]
                pos += 1
            else:
                payload_length = int.from_bytes(message[pos:pos + 4], "big")
                pos += 4
            id_length = 0
            if header & 0x08:
                id_length = message[pos]
                pos += 1
            record_type = message[pos:pos + type_length]
            pos += type_length + id_length
            payload = message[pos:pos + payload_length]
            pos += payload_length
            if pos > len(message):
                raise IndexError
            records.append((header & 0x07, record_type, payload))
    except IndexError as error:
        raise RuntimeError("malformed NDEF message") from error
    return records


def ndef_texts(message):
    """Return the text of every NDEF well-known text record in a message."""
    texts = []
    try:
        for tnf, record_type, payload in ndef_records(message):
            if tnf == 0x01 and record_type == b"T":
                status = payload[0]
                encoding = "utf-16" if status & 0x80 else "utf-8"
                texts.append(payload[1 + (status & 0x3F):].decode(encoding))
    except (IndexError, UnicodeDecodeError) as error:
        raise RuntimeError("malformed NDEF text record") from error
    return texts


def ndef_uris(message):
    """Return the URI of every NDEF well-known URI record in a message."""
    uris = []
    try:
        for tnf, record_type, payload in ndef_records(message):
            if tnf == 0x01 and record_type == b"U":
                uris.append(URI_PREFIXES[payload[0]] + payload[1:].decode("utf-8"))
    except (IndexError, UnicodeDecodeError) as error:
        raise RuntimeError("malformed NDEF URI record") from error
    return uris


def exchange(port, command):
    request = (command + "\n").encode("ascii")
    if port.write(request) != len(request):
        raise RuntimeError("could not send the complete command")
    response = port.read_until(b"\n", 322)
    if not response.endswith(b"\n"):
        raise RuntimeError("device response timed out or exceeded the limit")
    try:
        line = response[:-1].decode("ascii").removesuffix("\r")
    except UnicodeDecodeError as error:
        raise RuntimeError("device sent a non-ASCII response") from error
    if line.startswith("ERR "):
        raise RuntimeError(f"device error: {line[4:]}")
    return line


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True, help="serial port, e.g. COM3")
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("ping")
    commands.add_parser("read")
    commands.add_parser("read-text", help="print the text of NDEF text records")
    commands.add_parser("read-uri", help="print the URIs of NDEF URI records")
    write = commands.add_parser("write-hex", help="write a complete NDEF message as hex")
    write.add_argument("uid", help="7-byte tag UID from read")
    write.add_argument("message", help="complete NDEF message as hex")
    text = commands.add_parser("write-text", help="write a UTF-8 NDEF text record")
    text.add_argument("uid", help="7-byte tag UID from read")
    text.add_argument("text")
    uri = commands.add_parser("write-uri", help="write an NDEF URI record, e.g. a link")
    uri.add_argument("uid", help="7-byte tag UID from read")
    uri.add_argument("uri")
    args = parser.parse_args(argv)

    if args.command.startswith("write"):
        uid = parse_hex(args.uid, 7).hex().upper()
        if args.command == "write-hex":
            message = parse_hex(args.message)
        elif args.command == "write-text":
            message = text_ndef(args.text)
        else:
            message = uri_ndef(args.uri)
        if len(message) > MAX_NDEF:
            raise ValueError("NDEF message exceeds 142 bytes")
        request = f"WRITE {uid} {message.hex().upper()}"
    else:
        request = "READ" if args.command.startswith("read") else args.command.upper()

    # Hold DTR/RTS low: toggling them on open resets the ESP32-C6 over USB Serial/JTAG.
    port = serial.Serial(baudrate=115200, timeout=15, write_timeout=5)
    port.port = args.port
    port.dtr = False
    port.rts = False
    port.open()
    with port:
        port.reset_input_buffer()
        response = exchange(port, request)
    if request == "READ":
        parts = response.split(" ")
        if len(parts) != 3 or parts[0] != "OK":
            raise RuntimeError("invalid READ response")
        uid = parse_hex(parts[1], 7)
        message = parse_hex(parts[2])
        if len(message) > MAX_NDEF:
            raise RuntimeError("invalid READ response length")
        if args.command == "read":
            print(json.dumps({"uid": uid.hex().upper(), "ndef_hex": message.hex().upper()}))
            return
        kind, values = ("text", ndef_texts(message)) if args.command == "read-text" \
            else ("URI", ndef_uris(message))
        if not values:
            raise RuntimeError(f"tag has no NDEF {kind} record")
        for value in values:
            print(value)
    elif response == ("OK PONG" if args.command == "ping" else "OK"):
        print(response)
    else:
        raise RuntimeError("unexpected device response")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, RuntimeError, serial.SerialException) as error:
        print(f"Error: {error}", file=sys.stderr)
        sys.exit(1)
