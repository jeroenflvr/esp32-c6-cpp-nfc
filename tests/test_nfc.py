import io
import unittest
from unittest.mock import patch

from scripts import nfc


class FakePort:
    def __init__(self, response):
        self.response = response
        self.command = None

    def write(self, data):
        self.command = data
        return len(data)

    def read_until(self, delimiter, size):
        return self.response

    def reset_input_buffer(self):
        pass

    def open(self):
        self.opened_with = (self.dtr, self.rts)

    def __enter__(self):
        return self

    def __exit__(self, *args):
        pass


class NfcTests(unittest.TestCase):
    def test_text_record_and_size_limit(self):
        self.assertEqual(nfc.text_ndef("Hi"), bytes.fromhex("D101055402656E4869"))
        self.assertEqual(len(nfc.text_ndef("x" * 135)), 142)
        with self.assertRaises(ValueError):
            nfc.text_ndef("x" * 136)

    def test_read_empty_message(self):
        port = FakePort(b"OK 04010203040506 \n")
        with patch.object(nfc.serial, "Serial", return_value=port), \
             patch("sys.stdout", new_callable=io.StringIO) as stdout:
            nfc.main(["--port", "COM3", "read"])
        self.assertEqual(port.command, b"READ\n")
        self.assertEqual(port.port, "COM3")
        self.assertEqual(port.opened_with, (False, False))
        self.assertEqual(stdout.getvalue().strip(),
                         '{"uid": "04010203040506", "ndef_hex": ""}')

    def test_read_text_prints_text_records(self):
        # A URI record followed by an English and a UTF-16 text record.
        message = ("91010A55046E65732E726F636B73" "1101055402656E4869"
                   "5101075482656EFFFE4100")
        port = FakePort(f"OK 04010203040506 {message}\n".encode())
        with patch.object(nfc.serial, "Serial", return_value=port), \
             patch("sys.stdout", new_callable=io.StringIO) as stdout:
            nfc.main(["--port", "COM3", "read-text"])
        self.assertEqual(port.command, b"READ\n")
        self.assertEqual(stdout.getvalue().splitlines(), ["Hi", "A"])

    def test_read_text_rejects_missing_or_malformed_records(self):
        for message in ("D1010A55046E65732E726F636B73", "D101095402656E4869"):
            port = FakePort(f"OK 04010203040506 {message}\n".encode())
            with self.subTest(message=message), \
                 patch.object(nfc.serial, "Serial", return_value=port):
                with self.assertRaises(RuntimeError):
                    nfc.main(["--port", "COM3", "read-text"])

    def test_read_uri_expands_prefix_codes(self):
        # https:// prefix, a text record, then tel: prefix.
        message = ("91010A55046E65732E726F636B73" "1101055402656E4869"
                   "510105550531323334")
        port = FakePort(f"OK 04010203040506 {message}\n".encode())
        with patch.object(nfc.serial, "Serial", return_value=port), \
             patch("sys.stdout", new_callable=io.StringIO) as stdout:
            nfc.main(["--port", "COM3", "read-uri"])
        self.assertEqual(port.command, b"READ\n")
        self.assertEqual(stdout.getvalue().splitlines(), ["https://nes.rocks", "tel:1234"])

    def test_read_uri_rejects_missing_or_unknown_prefix(self):
        for message in ("D101055402656E4869", "D10102552461"):
            port = FakePort(f"OK 04010203040506 {message}\n".encode())
            with self.subTest(message=message), \
                 patch.object(nfc.serial, "Serial", return_value=port):
                with self.assertRaises(RuntimeError):
                    nfc.main(["--port", "COM3", "read-uri"])

    def test_write_uri_uses_longest_prefix_code(self):
        self.assertEqual(nfc.uri_ndef("https://nes.rocks"),
                         bytes.fromhex("D1010A55046E65732E726F636B73"))
        self.assertEqual(nfc.uri_ndef("https://www.a.b")[4], 0x02)
        self.assertEqual(nfc.uri_ndef("ftp://ftp.a")[4], 0x08)
        self.assertEqual(nfc.uri_ndef("geo:1,2")[4:], b"\x00geo:1,2")
        self.assertEqual(len(nfc.uri_ndef("https://" + "x" * 137)), 142)
        with self.assertRaises(ValueError):
            nfc.uri_ndef("https://" + "x" * 138)
        port = FakePort(b"OK\n")
        with patch.object(nfc.serial, "Serial", return_value=port), \
             patch("sys.stdout", new_callable=io.StringIO):
            nfc.main(["--port", "COM3", "write-uri", "04010203040506", "https://nes.rocks"])
        self.assertEqual(port.command,
                         b"WRITE 04010203040506 D1010A55046E65732E726F636B73\n")

    def test_write_text_includes_expected_uid(self):
        port = FakePort(b"OK\n")
        with patch.object(nfc.serial, "Serial", return_value=port), \
             patch("sys.stdout", new_callable=io.StringIO):
            nfc.main(["--port", "COM3", "write-text", "04010203040506", "Hi"])
        self.assertEqual(port.command, b"WRITE 04010203040506 D101055402656E4869\n")

    def test_errors_are_not_reported_as_success(self):
        for response in (b"ERR UID\n", b"OK", b"garbage\n"):
            port = FakePort(response)
            with self.subTest(response=response), \
                 patch.object(nfc.serial, "Serial", return_value=port):
                with self.assertRaises(RuntimeError):
                    nfc.main(["--port", "COM3", "ping"])

    def test_invalid_uid_is_rejected_before_opening_port(self):
        with patch.object(nfc.serial, "Serial") as serial_port:
            with self.assertRaises(ValueError):
                nfc.main(["--port", "COM3", "write-text", "0401", "Hi"])
            serial_port.assert_not_called()


if __name__ == "__main__":
    unittest.main()
