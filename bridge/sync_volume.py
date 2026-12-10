"""
MynouPAD PC Bridge (Windows)

Sends the Windows master volume to the MynouPAD over the USB serial port so the
OLED can show it. Protocol: one line per change, "V<0-100>\n", or "V-1\n" when muted.

Windows notifies the bridge whenever the volume or mute changes (no busy polling);
a slow 1 s check stays as a safety net, and the default output device is re-read
every few seconds so switching headphones/speakers is followed.

Install once (starts at every logon):   powershell -ExecutionPolicy Bypass -File install.ps1
Run by hand:                            python sync_volume.py [--port COM7] [-v]
Log file:                               %LOCALAPPDATA%\\MynouPAD\\bridge.log
"""

import argparse
import ctypes
import logging
import os
import sys
import threading
import time

import comtypes
import serial
import serial.tools.list_ports
from comtypes import COMObject, GUID
from pycaw.pycaw import (
    IAudioEndpointVolume,
    IAudioEndpointVolumeCallback,
    IMMDeviceEnumerator,
)

CLSID_MMDeviceEnumerator = GUID("{BCDE0395-E52F-467C-8E3D-C4579291692E}")

# Default USB IDs of an ESP32-S3 in TinyUSB mode (Espressif)
DEFAULT_VID = 0x303A
DEFAULT_PID = 0x1001

DEVICE_REFRESH_S = 5.0     # re-read the default output device
SAFETY_POLL_S = 1.0        # fallback check while notifications are active
FAST_POLL_S = 0.05         # used only if notifications can't be registered

LOG_DIR = os.path.join(os.environ.get("LOCALAPPDATA", os.path.expanduser("~")), "MynouPAD")
log = logging.getLogger("mynoupad")

volume_changed = threading.Event()


class VolumeCallback(COMObject):
    """Called by Windows (on its own thread) when volume or mute changes."""
    _com_interfaces_ = [IAudioEndpointVolumeCallback]

    def OnNotify(self, pNotify):
        volume_changed.set()
        return 0


def setup_logging(verbose):
    os.makedirs(LOG_DIR, exist_ok=True)
    handlers = [logging.FileHandler(os.path.join(LOG_DIR, "bridge.log"), encoding="utf-8")]
    if sys.stdout is not None:  # no console when run with pythonw / the .exe
        handlers.append(logging.StreamHandler(sys.stdout))
    logging.basicConfig(
        level=logging.DEBUG if verbose else logging.INFO,
        format="%(asctime)s %(levelname)s %(message)s",
        handlers=handlers,
    )


def single_instance():
    """Only one bridge per user session."""
    kernel32 = ctypes.windll.kernel32
    single_instance.handle = kernel32.CreateMutexW(None, False, "Local\\MynouPAD_Bridge")
    return kernel32.GetLastError() != 183  # ERROR_ALREADY_EXISTS


def find_pad_port(vid, pid):
    for p in serial.tools.list_ports.comports():
        if p.vid == vid and p.pid == pid:
            return p.device
    return None


class AudioEndpoint:
    """Default output device volume, with change notifications when available."""

    def __init__(self):
        self.volume = None
        self.callback = None
        self.last_refresh = 0.0

    def refresh(self):
        self.close()
        try:
            enumerator = comtypes.CoCreateInstance(
                CLSID_MMDeviceEnumerator, IMMDeviceEnumerator, comtypes.CLSCTX_ALL
            )
            device = enumerator.GetDefaultAudioEndpoint(0, 1)  # eRender, eMultimedia
            iface = device.Activate(IAudioEndpointVolume._iid_, comtypes.CLSCTX_ALL, None)
            self.volume = iface.QueryInterface(IAudioEndpointVolume)
        except Exception as e:
            log.debug("No audio endpoint: %s", e)
            self.volume = None
        if self.volume is not None:
            try:
                self.callback = VolumeCallback()
                self.volume.RegisterControlChangeNotify(self.callback)
            except Exception as e:
                log.info("Volume notifications unavailable, polling instead (%s)", e)
                self.callback = None
        self.last_refresh = time.monotonic()
        volume_changed.set()

    def close(self):
        if self.volume is not None and self.callback is not None:
            try:
                self.volume.UnregisterControlChangeNotify(self.callback)
            except Exception:
                pass
        self.callback = None
        self.volume = None

    def read(self):
        """0-100, -1 when muted, or None if there is no output device."""
        if self.volume is None:
            return None
        try:
            if self.volume.GetMute():
                return -1
            return int(round(self.volume.GetMasterVolumeLevelScalar() * 100))
        except Exception:
            self.close()
            return None

    @property
    def wait_s(self):
        return SAFETY_POLL_S if self.callback is not None else FAST_POLL_S


def main():
    ap = argparse.ArgumentParser(description="MynouPAD PC volume bridge")
    ap.add_argument("--port", help="fixed COM port (e.g. COM7); default: auto-detect")
    ap.add_argument("--vid", type=lambda v: int(v, 0), default=DEFAULT_VID, help="USB VID (default 0x303A)")
    ap.add_argument("--pid", type=lambda v: int(v, 0), default=DEFAULT_PID, help="USB PID (default 0x1001)")
    ap.add_argument("--list-ports", action="store_true", help="list COM ports and exit")
    ap.add_argument("-v", "--verbose", action="store_true", help="log every volume change")
    args = ap.parse_args()

    if args.list_ports:
        for p in serial.tools.list_ports.comports():
            vid = f"0x{p.vid:04X}" if p.vid is not None else "----"
            pid = f"0x{p.pid:04X}" if p.pid is not None else "----"
            print(f"{p.device:8} VID={vid} PID={pid}  {p.description}")
        return 0

    setup_logging(args.verbose)
    if not single_instance():
        log.info("Bridge already running.")
        return 0

    comtypes.CoInitializeEx(comtypes.COINIT_MULTITHREADED)
    log.info("MynouPAD bridge started (log: %s)", os.path.join(LOG_DIR, "bridge.log"))

    audio = AudioEndpoint()
    audio.refresh()
    ser = None
    last_sent = None

    while True:
        # 1. Connect (or reconnect) to the pad
        if ser is None:
            port = args.port or find_pad_port(args.vid, args.pid)
            if not port:
                time.sleep(2)
                continue
            try:
                ser = serial.Serial(port, 115200, timeout=0.1)
                log.info("MynouPAD connected on %s", port)
                time.sleep(1.5)       # the pad may reset when the port opens
                last_sent = None      # force a fresh value on the OLED
            except serial.SerialException as e:
                log.info("Can't open %s yet: %s", port, e)
                ser = None
                time.sleep(2)
                continue

        try:
            # 2. Pad log lines (handy for troubleshooting with -v)
            while ser.in_waiting > 0:
                line = ser.readline().decode("utf-8", errors="replace").strip()
                if line:
                    log.debug("pad: %s", line)

            # 3. Follow default-device changes (headphones <-> speakers)
            if time.monotonic() - audio.last_refresh > DEVICE_REFRESH_S:
                audio.refresh()

            # 4. Send the value when it changed
            vol = audio.read()
            if vol is not None and vol != last_sent:
                ser.write(f"V{vol}\n".encode())
                log.debug("volume -> %s", vol)
                last_sent = vol

            volume_changed.wait(audio.wait_s)
            volume_changed.clear()

        except (serial.SerialException, OSError):
            log.info("MynouPAD disconnected, waiting...")
            try:
                ser.close()
            except Exception:
                pass
            ser = None
            time.sleep(1)


if __name__ == "__main__":
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        pass
