#!/usr/bin/env python3
"""发布前统一选择版本。只有临时构建目录中的源码会改写版本号。"""
import argparse
import json
import re
from pathlib import Path


def version(text):
    if not re.fullmatch(r'(?:0|[1-9]\d{0,4})(?:\.(?:0|[1-9]\d{0,4})){2}', text):
        raise SystemExit('版本号必须为三段数字')
    parts = tuple(map(int, text.split('.')))
    if any(p > 65535 for p in parts):
        raise SystemExit('版本号超出 Windows 版本字段范围')
    return parts


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--version', default='')
    action = ap.add_mutually_exclusive_group(required=True)
    action.add_argument('--from-feed', type=Path)
    action.add_argument('--prepare', action='store_true')
    args = ap.parse_args()
    path = Path('CMakeLists.txt')
    text = path.read_text(encoding='utf-8')
    project = re.search(r'(?m)^project\(ycode VERSION ([0-9.]+) LANGUAGES C\)', text)
    baseline = version(project[1])
    if args.prepare:
        if version(args.version) < baseline:
            raise SystemExit('拒绝构建早于源码基线的版本')
        text = text[:project.start(1)] + args.version + text[project.end(1):]
        path.write_text(re.sub(r'(?m)^set\(YCODE_PRERELEASE ".*"\)$', 'set(YCODE_PRERELEASE "")', text), encoding='utf-8', newline='\n')
        return
    last = version(json.loads(args.from_feed.read_text(encoding='utf-8'))['version'])
    # 空清单表示该渠道尚未发布，首发沿用源码版本。
    next_version = baseline if baseline > last else (last[0], last[1], last[2] + 1)
    chosen = args.version or '.'.join(map(str, next_version))
    if version(chosen) <= last or version(chosen) < baseline:
        raise SystemExit('版本需要高于本渠道已发布版本，且不能低于源码基线')
    print(chosen)


if __name__ == '__main__':
    main()
