from pathlib import Path
import tempfile
import unittest

from scripts import init


class InitTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        init.write(self.root / "CMakeLists.txt",
                   "include(x)\r\nproject(xiao_starter)\r\n")
        init.write(self.root / "README.md",
                   "# Starter\r\n\r\nIntro.\r\n\r\n<!-- template:start -->\r\n"
                   "## Template\r\n<!-- template:end -->\r\n## Prerequisites\r\n")

    def test_renames_project_and_readme_preserving_line_endings(self):
        init.init(self.root, "my-sensor")

        self.assertEqual(init.read(self.root / "CMakeLists.txt"),
                         "include(x)\r\nproject(my-sensor)\r\n")
        self.assertEqual(init.read(self.root / "README.md"),
                         "# my-sensor\r\n\r\nIntro.\r\n\r\n## Prerequisites\r\n")

    def test_refuses_to_run_twice(self):
        init.init(self.root, "first")
        with self.assertRaisesRegex(RuntimeError, "already initialized"):
            init.init(self.root, "second")

    def test_invalid_name_changes_nothing(self):
        with self.assertRaisesRegex(RuntimeError, "Invalid NAME"):
            init.init(self.root, "my project")
        self.assertIn("project(xiao_starter)", init.read(self.root / "CMakeLists.txt"))

    def test_default_name_sanitizes_folder_name(self):
        self.assertEqual(init.default_name(Path("my sensor.v2")), "my_sensor_v2")


if __name__ == "__main__":
    unittest.main()
