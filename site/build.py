#!/usr/bin/env python3
"""Builds the GitHub Pages site into _site/. Python 3 only, no packages.

    python site/build.py                  write _site/
    python site/build.py --out <dir>      write the site somewhere else
    python site/build.py --url <address>  the address the site is served at (default: the project's GitHub Pages)
    python site/build.py --release <dir>  the files of a release, for the installer (install/). Without a
                                          manifest.json in there, the installer says there is no release yet

To look at the site on a PC:
    python site/build.py
    python -m http.server 8000 -d _site        then open http://localhost:8000

The stylesheet is kept in three parts in src/ and joined here, in this order:
    rd-tokens.css   the Risso Design tokens (compiled from that project's tokens.json)
    rd-bundle.css   the Risso Design components, as they stand
    site.css        what this site adds

The pages refer to the site's address through {{SITE_URL}} and {{BASE}}; this script fills them in. It stops if a
placeholder is left over, or if a page points at a file of the site that is not there.
"""
import base64, hashlib, io, json, os, re, shutil, sys, tarfile, urllib.request
from urllib.parse import urlparse

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
PAGES = ['index.html', '404.html', 'install/index.html']
FILES = ['site.js', 'favicon.png', 'apple-touch-icon.png', 'install/install.js']
FOLDERS = ['fonts', 'img']
CSS_PARTS = ['rd-tokens.css', 'rd-bundle.css', 'site.css']
SITE_URL = 'https://juano2310.github.io/fox_one/'
# The library that writes the flash. One version, checked against the hash the npm registry gives for it.
ESPTOOL_JS = '0.6.1'
ESPTOOL_JS_SHA512 = 'WNgQTfaEIgHyEiT56pI5v7Tq6Pzjc2XaibLxAtWY4v3zE2Ofk5ImkJY5foEUr0JrdkfHWf6rNizAewN4/kSpHw=='


def fail(message):
    sys.exit(f'build.py: {message}')


def args():
    a, found = sys.argv[1:], {'--out': os.path.join(ROOT, '_site'), '--url': SITE_URL, '--release': ''}
    while a:
        flag = a.pop(0)
        if flag not in found or not a:
            fail(f'unknown argument {flag} (use --out <dir>, --url <address>, --release <dir>)')
        found[flag] = a.pop(0)
    return os.path.abspath(found['--out']), found['--url'].rstrip('/') + '/', found['--release']


def installer(out, release):
    """Puts the release's firmware and esptool-js on the site, and returns what the installer page needs to know."""
    manifest = os.path.join(release, 'manifest.json')
    if not release or not os.path.exists(manifest):
        return {'available': False}
    info = json.load(open(manifest, encoding='utf-8'))
    os.makedirs(os.path.join(out, 'firmware'))
    for part in info['parts']:
        data = open(os.path.join(release, part['file']), 'rb').read()
        if hashlib.sha256(data).hexdigest() != part['sha256']:
            fail(f"{part['file']} does not match the release's manifest")
        open(os.path.join(out, 'firmware', part['file']), 'wb').write(data)
        part['path'] = '../firmware/' + part.pop('file')
    shutil.copy(manifest, os.path.join(out, 'firmware', 'manifest.json'))
    url = f'https://registry.npmjs.org/esptool-js/-/esptool-js-{ESPTOOL_JS}.tgz'
    data = urllib.request.urlopen(url, timeout=60).read()
    if base64.b64encode(hashlib.sha512(data).digest()).decode() != ESPTOOL_JS_SHA512:
        fail('esptool-js does not match its hash')
    vendor = f'vendor/esptool-js-{ESPTOOL_JS}'
    os.makedirs(os.path.join(out, vendor))
    with tarfile.open(fileobj=io.BytesIO(data), mode='r:gz') as t:
        for name in ('bundle.js', 'LICENSE'):
            open(os.path.join(out, vendor, name), 'wb').write(t.extractfile('package/' + name).read())
    return {'available': True, 'version': info['version'], 'board': {k: info[k] for k in ('chip', 'flash', 'parts')},
            'esptool': f'../{vendor}/bundle.js'}


def main():
    out, url, release = args()
    base = urlparse(url).path or '/'
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(os.path.join(out, 'install'))
    install = json.dumps(installer(out, release)).replace('<', '\\u003c')
    css = '\n'.join(open(os.path.join(HERE, 'src', part), encoding='utf-8').read().rstrip('\n') for part in CSS_PARTS) + '\n'
    open(os.path.join(out, 'site.css'), 'w', encoding='utf-8', newline='\n').write(css)
    for name in FILES:
        shutil.copy(os.path.join(HERE, name), os.path.join(out, name))
    for name in FOLDERS:
        shutil.copytree(os.path.join(HERE, name), os.path.join(out, name))
    refs = set(re.findall(r'url\(["\']?([^"\')]+)["\']?\)', css))
    for name in PAGES:
        page = open(os.path.join(HERE, name), encoding='utf-8').read()
        page = page.replace('{{SITE_URL}}', url).replace('{{BASE}}', base).replace('{{INSTALLER}}', install)
        left = re.findall(r'\{\{[A-Z_]+\}\}', page)
        if left:
            fail(f'{name}: nothing to fill {left[0]} with')
        open(os.path.join(out, name), 'w', encoding='utf-8', newline='\n').write(page)
        found = set(re.findall(r'(?:src|href)="([^"#?]+)', page)) | set(re.findall(r'--m:url\(([^)]+)\)', page))
        for srcset in re.findall(r'srcset="([^"]+)"', page):
            found |= {part.split()[0] for part in srcset.split(',')}
        refs |= {r if re.match(r'[a-z]+:|/', r) else os.path.normpath(os.path.join(os.path.dirname(name), r)) for r in found}
    # every file of the site that a page or the stylesheet points at is there
    missing = sorted(r for r in refs if not re.match(r'[a-z]+:|/|\./?$', r) and not os.path.exists(os.path.join(out, r)))
    if missing:
        fail('the pages point at files that are not in the site: ' + ', '.join(missing))
    open(os.path.join(out, '.nojekyll'), 'w').close()
    size = sum(os.path.getsize(os.path.join(d, f)) for d, _, fs in os.walk(out) for f in fs)
    print(f'{out}: {sum(len(fs) for _, _, fs in os.walk(out))} files, {size / 1e6:.1f} MB, for {url}')


if __name__ == '__main__':
    main()
