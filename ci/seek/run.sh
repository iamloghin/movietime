set -eu
cd ci/seek
adb install build/outputs/apk/debug/*.apk
adb reverse tcp:18181 tcp:18181
python3 server.py >req.log &
adb logcat -c
(adb logcat -s MTProbe:I | grep -m1 'expire' && touch expired) &
timeout 75 adb shell am instrument -w mt.probe/mt.probe.Probe || true
adb logcat -d -s MTProbe:I
cat req.log
adb logcat -d -s AndroidRuntime:E |tail -30
grep -q expired req.log
adb logcat -d -s MTProbe:I |grep done