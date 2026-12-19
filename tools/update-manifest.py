#!/usr/bin/env python3
"""同一渠道的所有桌面包就绪后，生成一份待签名清单。"""
import argparse, datetime, hashlib, json, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def summary(version, lang):
    """the changelog's first paragraph after its front matter, one line"""
    path = os.path.join(ROOT, 'changelog', '%s.%s.md' % (version, lang))
    try:
        text = open(path, encoding='utf-8').read()
    except OSError:
        return ''
    parts = text.split('---', 2)
    body = parts[2] if len(parts) == 3 else text
    para = []
    for line in body.strip().splitlines():
        if not line.strip() or line.startswith('#'):
            if para:
                break
            continue
        para.append(line.strip())
    return ' '.join(para)[:400]


def sha256(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''):
            h.update(block)
    return h.hexdigest()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--version', required=True)
    ap.add_argument('--dist', required=True)
    ap.add_argument('--channel', required=True, choices=['dev', 'release'])
    ap.add_argument('--repo', default=os.environ.get('GITHUB_REPOSITORY'))
    ap.add_argument('--site', default=os.environ.get('RCODE_SITE'))
    ap.add_argument('--rollout', type=int, default=100)
    ap.add_argument('--critical', action='store_true')
    ap.add_argument('--min-from', default='')
    a = ap.parse_args()
    if not a.repo: ap.error('请指定目标发布仓库 --repo')
    v = a.version
    if not re.fullmatch(r'(?:0|[1-9]\d{0,8})(?:\.(?:0|[1-9]\d{0,8})){2}', v):
        sys.exit('版本号必须为三段数字')
    dev = a.channel == 'dev'
    tag = ('dev-v' if dev else 'v') + v
    base = f'https://github.com/{a.repo}/releases/download/{tag}/'
    page = f'https://github.com/{a.repo}/releases/tag/{tag}'
    stem = ('rcode-dev-' if dev else 'rcode-') + v
    required = {
        'macos-arm64': ('app-zip', stem + '-macos-arm64.zip'),
        'windows-x64-dev' if dev else 'windows-x64': ('nsis', stem + '-windows-x64-setup.exe'),
        'linux-x64': ('notify', stem + '-linux-x64.tar.gz'),
        'linux-arm64': ('notify', stem + '-linux-arm64.tar.gz'),
    }
    files = {}
    for platform, (kind, name) in required.items():
        path = os.path.join(a.dist, name)
        if not os.path.isfile(path) or not 0 < os.path.getsize(path) <= 512 << 20:
            sys.exit('缺包或大小无效 ' + name)
        files[platform] = {'kind': kind, 'url': base + name, 'size': os.path.getsize(path), 'sha256': sha256(path)}
    anchor = '#v' + v
    m = {
        'schema': 1,
        'version': v,
        'channel': 'preview' if dev else 'stable',
        'date': datetime.date.today().isoformat(),
        'notes': {'en': a.site.rstrip('/') + '/changelog/' + anchor if a.site else page, 'zh': a.site.rstrip('/') + '/zh/changelog/' + anchor if a.site else page},
        'summary': {'en': summary(v, 'en'), 'zh': summary(v, 'zh')},
        'critical': a.critical,
        'rollout': max(0, min(100, a.rollout)),
        'files': files,
    }
    if a.min_from:
        m['min_from'] = a.min_from
    out = os.path.join(a.dist, 'dev.json' if dev else 'stable.json')
    with open(out, 'w', encoding='utf-8') as f:
        json.dump(m, f, ensure_ascii=False, separators=(',', ':'))
    print(out)


if __name__ == '__main__':
    main()
