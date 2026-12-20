"""Fills reviewed translations into the Qt .ts catalogs.

Only source strings listed in the dictionaries below are translated. Every
other message stays unfinished and falls back to English at run time, which is
the honest behavior for a partial catalog. Run lupdate before this script and
lrelease (or the CMake translation target) afterwards.
"""

from __future__ import annotations

import json
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

GERMAN = {
    "All day": "Ganztägig",
    "Title": "Titel",
    "Time": "Zeit",
    "Today": "Heute",
    "No workspace open": "Kein Arbeitsbereich geöffnet",
    "No workspace is open.": "Es ist kein Arbeitsbereich geöffnet.",
    "Workspace": "Arbeitsbereich",
    "Not started": "Nicht begonnen",
    "No scheduled entries in this period.": "Keine geplanten Einträge in diesem Zeitraum.",
    "Academics": "Studium",
    "Category": "Kategorie",
    "Recorded": "Erfasst",
    "Date": "Datum",
    "Duration": "Dauer",
    "Calendar": "Kalender",
    "Day": "Tag",
    "Kind": "Art",
    "Unspecified": "Nicht angegeben",
    "Coordination": "Koordination",
    "Responsibility": "Verantwortlichkeit",
    "Decisions": "Entscheidungen",
    "Urgency": "Dringlichkeit",
    "Importance": "Wichtigkeit",
    "Due": "Fällig",
    "Model-based estimate": "Modellbasierte Schätzung",
    "Insights": "Erkenntnisse",
    "Responsibilities": "Verantwortlichkeiten",
    "Scenarios": "Szenarien",
    "Settings": "Einstellungen",
    "Quit Equilorien": "Equilorien beenden",
    "Toggle light or dark theme": "Helles oder dunkles Thema umschalten",
    "Refresh current workspace": "Aktuellen Arbeitsbereich aktualisieren",
    "Apply": "Anwenden",
    "In progress": "In Bearbeitung",
    "Blocked": "Blockiert",
    "Done": "Erledigt",
    "now": "jetzt",
    "Courses": "Kurse",
    "Grading": "Bewertung",
    "Assessments": "Leistungsnachweise",
    "Availability heatmap": "Verfügbarkeits-Heatmap",
    "Chart": "Diagramm",
    "No data to display": "Keine Daten anzuzeigen",
    "Search responsibilities": "Verantwortlichkeiten durchsuchen",
    "Bulk edit": "Massenbearbeitung",
    "Capture": "Erfassen",
    "Cancel": "Abbrechen",
    "Save": "Speichern",
    "Back up now": "Jetzt sichern",
    "Language": "Sprache",
    "Theme": "Thema",
    "Light": "Hell",
    "Dark": "Dunkel",
    "Week": "Woche",
    "Month": "Monat",
    "Agenda": "Agenda",
}

CHINESE = {
    "All day": "全天",
    "Title": "标题",
    "Time": "时间",
    "Today": "今天",
    "No workspace open": "未打开工作区",
    "No workspace is open.": "尚未打开工作区。",
    "Workspace": "工作区",
    "Not started": "未开始",
    "No scheduled entries in this period.": "此时间段内没有已安排的条目。",
    "Academics": "学业",
    "Category": "类别",
    "Recorded": "已记录",
    "Date": "日期",
    "Duration": "时长",
    "Calendar": "日历",
    "Day": "日",
    "Kind": "类型",
    "Unspecified": "未指定",
    "Coordination": "协调",
    "Responsibility": "责任事项",
    "Decisions": "决策",
    "Urgency": "紧急度",
    "Importance": "重要度",
    "Due": "截止",
    "Model-based estimate": "基于模型的估计",
    "Insights": "洞察",
    "Responsibilities": "责任事项",
    "Scenarios": "情景",
    "Settings": "设置",
    "Quit Equilorien": "退出 Equilorien",
    "Toggle light or dark theme": "切换浅色或深色主题",
    "Refresh current workspace": "刷新当前工作区",
    "Apply": "应用",
    "In progress": "进行中",
    "Blocked": "受阻",
    "Done": "完成",
    "now": "现在",
    "Courses": "课程",
    "Grading": "评分",
    "Assessments": "考核",
    "Availability heatmap": "可用时间热力图",
    "Chart": "图表",
    "No data to display": "没有可显示的数据",
    "Search responsibilities": "搜索责任事项",
    "Bulk edit": "批量编辑",
    "Capture": "记录",
    "Cancel": "取消",
    "Save": "保存",
    "Back up now": "立即备份",
    "Language": "语言",
    "Theme": "主题",
    "Light": "浅色",
    "Dark": "深色",
    "Week": "周",
    "Month": "月",
    "Agenda": "日程",
}


def fill(path: Path, translations: dict[str, str]) -> tuple[int, int]:
    tree = ET.parse(path)
    root = tree.getroot()
    filled = 0
    total = 0
    for message in root.iter("message"):
        total += 1
        source = message.findtext("source")
        translation = message.find("translation")
        if source in translations and translation is not None:
            translation.text = translations[source]
            translation.attrib.pop("type", None)
            filled += 1
    tree.write(path, encoding="utf-8", xml_declaration=True)
    return filled, total


def load_extra(language: str) -> dict[str, str]:
    """Reviewed batches live as JSON files under tools/translations/<language>/."""
    directory = Path(__file__).resolve().parent / "translations" / language
    combined: dict[str, str] = {}
    if directory.exists():
        for path in sorted(directory.glob("*.json")):
            combined.update(json.loads(path.read_text(encoding="utf-8")))
    return combined


def main() -> int:
    base = Path(__file__).resolve().parent.parent / "resources" / "translations"
    for name, catalog, language in (
        ("equilorien_de.ts", GERMAN, "de"),
        ("equilorien_zh_CN.ts", CHINESE, "zh"),
    ):
        path = base / name
        if not path.exists():
            print(f"missing {path}", file=sys.stderr)
            return 1
        merged = {**catalog, **load_extra(language)}
        filled, total = fill(path, merged)
        print(f"{name}: {filled} of {total} messages translated")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
