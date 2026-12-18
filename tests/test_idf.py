import os
from pathlib import Path
import unittest
from unittest.mock import patch

from scripts import idf


class LauncherTests(unittest.TestCase):
    def test_target_and_port_are_passed_as_arguments(self):
        environment = {"PORT": "port with spaces"}
        idf_environment = {"IDF_PYTHON_ENV_PATH": str(Path("venv"))}
        with patch.dict(os.environ, environment, clear=True), \
             patch.object(idf.sys, "argv", ["idf.py", "flash-monitor"]), \
             patch.object(idf, "idf_environment", return_value=idf_environment), \
             patch.object(idf, "run") as run:
            idf.main()

        command = run.call_args.args[0]
        self.assertIn("IDF_TARGET=esp32c6", command)
        self.assertIn(idf.ROOT / "build" / "esp32c6", command)
        self.assertEqual(command[-4:], ["-p", "port with spaces", "flash", "monitor"])
        self.assertEqual(run.call_args.kwargs["env"], idf_environment)

    def test_unknown_action_fails_before_invoking_idf(self):
        with patch.object(idf.sys, "argv", ["idf.py", "deploy"]), \
             patch.object(idf, "idf_environment") as environment:
            with self.assertRaisesRegex(RuntimeError, "Unknown action"):
                idf.main()
            environment.assert_not_called()


if __name__ == "__main__":
    unittest.main()
