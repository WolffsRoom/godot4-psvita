"""Assemble portable macOS editor support files beside Godot4Vita.app."""

import locale
import os
import re
import shutil
import subprocess
from pathlib import Path

TRANSLATIONS = {
    "en": {
        "Preenche Release, Icon, Background e Startup com o template e as imagens padrão incluídas.": (
            "Populate Release, Icon, Background, and Startup using the provided template and default images."
        ),
        "Restaura os padrões incluídos no editor. Campos vazios usam esses arquivos automaticamente.": (
            "Restores the defaults included in the editor. Empty fields automatically use these files."
        ),
    },
    "pt": {},
}

ROOT = Path(__file__).resolve().parents[4]
SOURCE = ROOT / "godot4-psvita/platform/vita/editor/addons/psvita"
OUT = ROOT / "editor-vita-integrado-macos"
SUPPORT = OUT / "vita"
SUPPORT.mkdir(parents=True, exist_ok=True)

BASE_DIR_EXPR = (
    '(OS.get_executable_path().get_base_dir().path_join("../../..") '
    'if OS.get_name() == "macOS" and "/Contents/MacOS" in OS.get_executable_path() '
    "else OS.get_executable_path().get_base_dir())"
)


def detect_host_lang() -> str:
    """
    Detect language of host system to translate for user

    :return: Host language
    :rtype: str
    """
    for env_key in ("LC_ALL", "LC_MESSAGES", "LANG"):
        val = os.environ.get(env_key, "")
        if val and not val.startswith(("C", "POSIX")):
            code = val.split(".", 1)[0].replace("-", "_").split("_", 1)[0].lower()
            if code:
                return code

    try:
        out = subprocess.check_output(
            ["defaults", "read", "-g", "AppleLocale"],
            text=True,
            stderr=subprocess.DEVNULL,
        ).strip()
        if out:
            return out.replace("-", "_").split("_", 1)[0].lower()
    except Exception:
        pass

    loc = (locale.getlocale()[0] or "").split("_", 1)[0].lower()
    return loc or "en"


def apply_translations(original_text: str, target_lang: str) -> str:
    """
    Converts the text based on the host language

    :param original_text: Text to be translated
    :type original_text: str
    :param target_lang: Language to translate into
    :type target_lang: str
    :return: The translated text
    :rtype: str
    """
    mapping = TRANSLATIONS.get(target_lang, TRANSLATIONS["en"])
    for pt_str, translated in mapping.items():
        original_text = original_text.replace(pt_str, translated)
    return original_text

LANG = os.environ.get("BUILD_LANG") or detect_host_lang()

for name in (
    "platform.gd",
    "defaults_inspector.gd",
    "trophy_tools.gd",
    "trophy_panel.gd",
):
    text = (SOURCE / name).read_text(encoding="utf-8")
    text = text.replace("const TEMPLATE =", "static var TEMPLATE =")
    text = text.replace("const DEFAULT_DIR =", "static var DEFAULT_DIR =")
    text = re.sub(
        r'"res://addons/psvita/([^"\n]*)"',
        lambda m: f'({BASE_DIR_EXPR}).simplify_path().path_join("vita/{m[1]}")',
        text,
    )
    if name == "defaults_inspector.gd":
        text = text.replace(
            "Preenche Release, Icon, Background e Startup "
            + "com o template e as imagens padrão incluídas.",
            "Restaura os padrões incluídos no editor. "
            + "Campos vazios usam esses arquivos automaticamente.",
        )
        text = text.replace(
            'preset.set("custom_template/release", VitaPlatform.TEMPLATE)',
            'preset.set("custom_template/release", "")',
        )
        text = text.replace(
            "preset.set(key, VitaPlatform.default_asset_path(key))",
            'preset.set(key, "")',
        )
    text = apply_translations(text, LANG)
    (SUPPORT / name).write_text(text, encoding="utf-8")

for name in ("defaults", "previews"):
    src_dir = SOURCE / name
    if src_dir.exists():
        shutil.copytree(src_dir, SUPPORT / name, dirs_exist_ok=True)

icon_src = SOURCE / "iconGodotPSV.png"
if icon_src.exists():
    shutil.copy2(icon_src, SUPPORT / "iconGodotPSV.png")

(SUPPORT / "templates").mkdir(exist_ok=True)
template_src = ROOT / "editor-vita/ProjetoVita/addons/psvita/templates/vita_release.zip"
if template_src.exists():
    shutil.copy2(template_src, SUPPORT / "templates/vita_release.zip")

for source, destination in (
    ("LICENSE.txt", "LICENSE-Godot.txt"),
    ("COPYRIGHT.txt", "COPYRIGHT.txt"),
    ("AUTHORS.md", "AUTHORS.md"),
):
    src_file = ROOT / "godot4-psvita" / source
    if src_file.exists():
        shutil.copy2(src_file, OUT / destination)

(OUT / "_sc_").touch(exist_ok=True)
print(OUT)
