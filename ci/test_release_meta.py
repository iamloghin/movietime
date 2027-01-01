"""Offline metadata and updater wiring checks. No signing material required."""
import unittest
from unittest.mock import patch
from pathlib import Path
from release_meta import FILES, android, native, stage, validate, versions

CURRENT = 'v2026.12.30-1'
NEXT = 'v2026.12.30-2'


class Release(unittest.TestCase):
    def test_sequence(self):
        tags = [CURRENT, NEXT, 'v2026.12.30-99', 'v2026.12.31-1', 'v2027.01.01-1', 'v2028.02.29-1']
        results = [(code, tuple(map(int, v.split('.')))) for code, v in map(versions, tags)]
        for a, b in zip(results, results[1:]):
            self.assertLess(a[0], b[0])
            self.assertLess(a[1], b[1])
        self.assertEqual(results[1][0], 2026123002)
        latest = dict(tag_name=CURRENT, draft=False, prerelease=False)
        validate(NEXT, latest)
        for tag in ['', CURRENT, 'v2026.12.29-9', 'v2027.02.29-1', NEXT + '-beta',
                    NEXT + '\n', 'v2027.01.01-0', 'v2027.01.01-01', 'v2027.01.01-100']:
            with self.assertRaises(ValueError):
                validate(tag, latest)
        with self.assertRaises(ValueError):
            validate(NEXT, dict(latest, prerelease=True))

    def test_stage(self):
        for platform, name in [('android-phone', 'android-phone/app/build.gradle'),
                               ('webos', 'pkg/appinfo.json'), ('tizen', 'tizentv/tizen-manifest.xml')]:
            source = (Path(platform) / name).read_text()
            with patch.object(Path, 'read_text', return_value=source), patch.object(Path, 'write_text') as write:
                stage(platform, NEXT)
                result = write.call_args.args[0]
                self.assertIn(versions(NEXT)[1], result)
                if platform == 'android-phone':
                    self.assertIn('versionCode 2026123002', result)

    def test_binaries(self):
        data = b'\x7fELFtestMT_RELEASE:' + NEXT.encode() + b'\0'
        native(data, NEXT)
        for wrong in [data[:-1], data + data, data.replace(NEXT.encode(), CURRENT.encode())]:
            with self.assertRaises(ValueError):
                native(wrong, NEXT)
        for platform, role, version in [('android-phone', 'phone', versions(NEXT)[1]), ('android-tv', 'tv', NEXT)]:
            line = f"package: name='app.movietime.{role}' versionCode='2026123002' versionName='{version}'"
            android(line, platform, NEXT)
            for wrong in [line.replace(role, 'other'), line.replace('3002', '3001'), line + '\napplication-debuggable']:
                with self.assertRaises(ValueError):
                    android(wrong, platform, NEXT)

    def test_wiring(self):
        for platform, asset in FILES.items():
            src = (Path(platform) / 'src/core/update.c').read_text()
            self.assertIn('iamloghin/movietime/releases/latest', src)
            self.assertIn('MT_RUNNING_TAG', src)
            self.assertIn('mt_release_newer(best', src)
            self.assertIn('mt_release_matches(r, "' + asset + '")', src.replace('UPD_APK', '"movietime-androidtv.apk"'))
            install = src.split('void update_install(void) {')[1].split('\n}')[0]
            if platform == 'tizen':
                samsung = install.split('#ifdef SB_TIZEN')[1].split('#endif')[0]
                self.assertIn('app_open_external(U.avail.url', samsung)
                self.assertIn('return;', samsung)
            if platform == 'webos':
                self.assertIn('U.avail.html', src)
                self.assertNotIn('subscribe', install)


if __name__ == '__main__':
    unittest.main()
