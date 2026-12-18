import os
from pathlib import Path
import unittest
from unittest.mock import patch

from scripts import idf


class LauncherTests(unittest.TestCase):
    def test_default_board_is_esp32c6(self):
        with patch.dict(os.environ, {}, clear=True), \
             patch.object(idf.sys, "argv", ["idf.py", "build"]), \
             patch.object(idf, "idf_environment", return_value={"IDF_PYTHON_ENV_PATH": "venv"}), \
             patch.object(idf, "run") as run:
            idf.main()
        self.assertIn("IDF_TARGET=esp32c6", run.call_args.args[0])

    def test_selected_board_and_port_are_passed_as_arguments(self):
        for board in idf.TARGETS:
            with self.subTest(board=board):
                environment = {"BOARD": board, "PORT": "port with spaces"}
                idf_environment = {"IDF_PYTHON_ENV_PATH": str(Path("venv"))}
                with patch.dict(os.environ, environment, clear=True), \
                     patch.object(idf.sys, "argv", ["idf.py", "flash-monitor"]), \
                     patch.object(idf, "idf_environment", return_value=idf_environment), \
                     patch.object(idf, "run") as run:
                    idf.main()

                command = run.call_args.args[0]
                self.assertIn(f"IDF_TARGET={board}", command)
                self.assertIn(str(idf.ROOT / "build" / board), str(command))
                self.assertEqual(command[-4:], ["-p", "port with spaces", "flash", "monitor"])
                self.assertEqual(run.call_args.kwargs["env"], idf_environment)

    def test_invalid_board_fails_before_invoking_idf(self):
        with patch.dict(os.environ, {"BOARD": "esp32"}, clear=True), \
             patch.object(idf.sys, "argv", ["idf.py", "build"]), \
             patch.object(idf, "idf_environment") as environment:
            with self.assertRaisesRegex(RuntimeError, "Unsupported BOARD"):
                idf.main()
            environment.assert_not_called()


if __name__ == "__main__":
    unittest.main()
