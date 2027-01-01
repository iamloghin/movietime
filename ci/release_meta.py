"""Official MovieTime release contract. Only stage in disposable CI checkouts."""
import datetime as dt
import hashlib
import io
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tarfile
import xml.etree.ElementTree as ET
import zipfile

FILES = dict(zip(('android-phone', 'android-tv', 'tizen', 'webos'),
                 ('movietime-android.apk', 'movietime-androidtv.apk',
                  'movietime-tizen.tpk', 'movietime-webos.ipk')))


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def versions(tag):
    require(re.fullmatch(r'v20[0-9]{2}\.[0-9]{2}\.[0-9]{2}-[1-9][0-9]?', tag), 'Invalid release tag')
    date, serial = tag[1:].split('-')
    day = dt.date.fromisoformat(date.replace('.', '-'))
    code = int(date.replace('.', '')) * 100 + int(serial)
    require(2026123001 <= code <= 2100000000, 'Outside Android release range')
    # Three bounded numeric fields, increasing even on the same day.
    ordinal = day.timetuple().tm_yday
    return code, f'{day.year % 100}.{ordinal // 10}.{ordinal % 10 * 100 + int(serial)}'


def validate(tag, latest):
    code, version = versions(tag)
    require(latest['draft'] is False and latest['prerelease'] is False and
            code > versions(latest['tag_name'])[0], 'Expected a newer official release')
    print(tag, code, version)


def stage(platform, tag):
    code, version = versions(tag)
    if platform == 'android-phone':
        path = Path('android-phone/app/build.gradle')
        text = path.read_text()
        for pattern, replacement in [(r'(?m)^        versionCode [0-9]+$', f'        versionCode {code}'),
                                     (r"(?m)^        versionName '[0-9.]+'$", f"        versionName '{version}'")]:
            text, count = re.subn(pattern, replacement, text)
            require(count == 1, 'Unexpected Gradle version declaration')
        path.write_text(text)
    elif platform == 'tizen':
        path = Path('tizentv/tizen-manifest.xml')
        text, count = re.subn(r'package="MovTime01" version="[0-9.]+"',
                              f'package="MovTime01" version="{version}"', path.read_text())
        require(count == 1, 'Unexpected Tizen manifest')
        path.write_text(text)
    elif platform == 'webos':
        path = Path('pkg/appinfo.json')
        info = json.loads(path.read_text())
        require(info['id'] == 'tv.movietime.app', 'Unexpected LG app')
        info['version'] = version
        path.write_text(json.dumps(info, indent=2) + '\n')
    else:
        require(platform == 'android-tv', 'Unknown platform')  # Gradle reads MOVIETIME_RELEASE


def native(data, tag):
    require(data.startswith(b'\x7fELF') and data.count(b'MT_RELEASE:') == 1 and
            b'MT_RELEASE:' + tag.encode() + b'\0' in data, 'Updater tag mismatch')


def android(info, platform, tag):
    code, version = versions(tag)
    role = 'phone' if platform == 'android-phone' else 'tv'
    expected = version if role == 'phone' else tag
    require(info.startswith(f"package: name='app.movietime.{role}' versionCode='{code}' versionName='{expected}'")
            and 'application-debuggable' not in info, 'Unexpected APK metadata')


def check(path, platform, tag):
    code, version = versions(tag)
    if platform == 'webos':
        data = subprocess.check_output(['ar', 'p', path, 'data.tar.gz'])
        with tarfile.open(fileobj=io.BytesIO(data), mode='r:gz') as tar:
            matches = [m for m in tar if m.name.endswith('/tv.movietime.app/appinfo.json')]
            require(len(matches) == 1, 'Missing or duplicate appinfo')
            info = json.load(tar.extractfile(matches[0]))
            require((info['id'], info['version'], info['main']) ==
                    ('tv.movietime.app', version, 'stremioorigin'), 'Wrong IPK')
            native(tar.extractfile(matches[0].name.rsplit('/', 1)[0] + '/stremioorigin').read(), tag)
    else:
        with zipfile.ZipFile(path) as z:
            require(len(z.namelist()) == len(set(z.namelist())), 'Duplicate archive entries')
            if platform == 'tizen':
                root = ET.fromstring(z.read('tizen-manifest.xml'))
                require(root.get('package') == 'MovTime01' and root.get('version') == version and
                        root.find('{*}ui-application').get('appid') == 'MovTime01.MovieTime', 'Wrong TPK')
                info = json.loads(z.read('res/appinfo.json'))
                require(info == dict(id='MovTime01.MovieTime', version=version), 'Wrong TPK appinfo')
                for folder in ('lib', 'res'):
                    native(z.read(folder + '/libstremioorigin.so'), tag)
            else:
                tool = Path(os.environ['ANDROID_HOME']) / 'build-tools/35.0.0/aapt'
                android(subprocess.check_output([tool, 'dump', 'badging', path], text=True), platform, tag)
                libs = {n for n in z.namelist() if n.endswith('/libmain.so')}
                require(libs == {'lib/armeabi-v7a/libmain.so', 'lib/arm64-v8a/libmain.so'}, 'APK ABIs')
                for name in libs:
                    native(z.read(name), tag)
    print(path, tag, code, version, hashlib.sha256(path.read_bytes()).hexdigest())


if __name__ == '__main__':
    tag = os.environ['MOVIETIME_RELEASE']
    versions(tag)
    mode, *args = sys.argv[1:]
    if mode == 'validate':
        validate(tag, json.load(sys.stdin))
    elif mode == 'stage':
        stage(*args, tag)
    else:
        require(mode in ('unsigned', 'signed'), 'Unknown verification mode')
        folder = Path(mode)
        names = set(FILES.values())
        if mode == 'signed':
            sums = ''.join(hashlib.sha256((folder / n).read_bytes()).hexdigest() + '  ' + n + '\n'
                           for n in sorted(names))
            require((folder / 'SHA256SUMS').read_text() == sums, 'Digest mismatch')
            names.add('SHA256SUMS')
        require({p.name for p in folder.iterdir()} == names, 'Unexpected artifact set')
        for platform, name in FILES.items():
            check(folder / name, platform, tag)
