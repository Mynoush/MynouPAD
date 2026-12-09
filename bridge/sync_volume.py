"""
MynouPAD PC Bridge (Windows)

Sends the Windows master volume to the MynouPAD over the USB serial port so the
OLED can show it. Protocol: one line per change, "V<0-100>\n", or "V-1\n" when muted.

Usage:
    pip install -r requirements.txt
    python sync_volume.py                 # auto-detects the pad by USB VID/PID
    python sync_volume.py --port COM7     # or force a port
    pythonw sync_volume.py                # run without a console window
"""

import argparse
import ctypes
import sys
import time

import comtypes
import serial
import serial.tools.list_ports
from comtypes import GUID
from pycaw.pycaw import IAudioEndpointVolume, IMMDeviceEnumerator

# IDs de Hardware do Windows (Audio)
CLSID_MMDeviceEnumerator = GUID("{BCDE0395-E52F-467C-8E3D-C4579291692E}")

# VID/PID padrão do ESP32-S3 em modo TinyUSB (Espressif)
DEFAULT_VID = 0x303A
DEFAULT_PID = 0x1001

# Reabre o dispositivo de áudio de tempos em tempos para acompanhar
# a troca do dispositivo de saída padrão (ex.: fone -> caixa de som).
AUDIO_REFRESH_S = 5.0


def instancia_unica():
    """Impede duas cópias rodando (o atalho do MynouPAD pode disparar mais de uma vez)."""
    kernel32 = ctypes.windll.kernel32
    kernel32.CreateMutexW(None, False, "Global\\MynouPAD_SyncVolume")
    ERROR_ALREADY_EXISTS = 183
    return kernel32.GetLastError() != ERROR_ALREADY_EXISTS


def encontrar_porta_mynoupad(vid, pid):
    """Varre as portas COM em busca do VID/PID do ESP32-S3."""
    for porta in serial.tools.list_ports.comports():
        if porta.vid == vid and porta.pid == pid:
            return porta.device
    return None


def obter_controle_volume():
    try:
        enumerador = comtypes.CoCreateInstance(
            CLSID_MMDeviceEnumerator, IMMDeviceEnumerator, comtypes.CLSCTX_ALL
        )
        dispositivo = enumerador.GetDefaultAudioEndpoint(0, 1)  # eRender, eMultimedia
        interface = dispositivo.Activate(IAudioEndpointVolume._iid_, comtypes.CLSCTX_ALL, None)
        return ctypes.cast(interface, ctypes.POINTER(IAudioEndpointVolume))
    except Exception:
        return None


def ler_volume(controle):
    """Retorna 0-100, ou -1 quando mudo."""
    if controle.GetMute():
        return -1
    return int(round(controle.GetMasterVolumeLevelScalar() * 100))


def main():
    parser = argparse.ArgumentParser(description="MynouPAD PC volume bridge")
    parser.add_argument("--port", help="Porta COM fixa (ex.: COM7). Padrão: detecção automática")
    parser.add_argument("--vid", type=lambda v: int(v, 0), default=DEFAULT_VID, help="USB VID (padrão 0x303A)")
    parser.add_argument("--pid", type=lambda v: int(v, 0), default=DEFAULT_PID, help="USB PID (padrão 0x1001)")
    parser.add_argument("--list-ports", action="store_true", help="Lista as portas COM e sai")
    args = parser.parse_args()

    if args.list_ports:
        for p in serial.tools.list_ports.comports():
            vid = f"0x{p.vid:04X}" if p.vid is not None else "----"
            pid = f"0x{p.pid:04X}" if p.pid is not None else "----"
            print(f"{p.device:8} VID={vid} PID={pid}  {p.description}")
        return 0

    if not instancia_unica():
        print("MynouPAD Sync já está em execução.")
        return 0

    comtypes.CoInitialize()
    print("--- MynouPAD Sync Service Iniciado ---")

    ser = None
    controle_volume = obter_controle_volume()
    ultimo_refresh_audio = time.monotonic()
    ultimo_vol = -2

    while True:
        # 1. Conexão automática (ou reconexão)
        if ser is None:
            porta = args.port or encontrar_porta_mynoupad(args.vid, args.pid)
            if not porta:
                time.sleep(2)
                continue
            try:
                ser = serial.Serial(porta, 115200, timeout=0.1)
                print(f"MynouPAD conectado na porta: {porta}")
                time.sleep(2)
                ultimo_vol = -2  # força atualização da tela
            except serial.SerialException as e:
                # Porta ocupada (ex.: Serial Monitor aberto) ou dispositivo reiniciando
                print(f"Não foi possível abrir {porta}: {e}")
                ser = None
                time.sleep(2)
                continue

        # 2. Loop de sincronização
        try:
            # Logs vindos do ESP32
            if ser.in_waiting > 0:
                linha = ser.readline().decode("utf-8", errors="replace").strip()
                if linha:
                    print(f"ESP32: {linha}")

            # Acompanha troca do dispositivo de áudio padrão
            if controle_volume is None or time.monotonic() - ultimo_refresh_audio > AUDIO_REFRESH_S:
                controle_volume = obter_controle_volume() or controle_volume
                ultimo_refresh_audio = time.monotonic()

            if controle_volume is not None:
                try:
                    vol_atual = ler_volume(controle_volume)
                except Exception:
                    controle_volume = None  # dispositivo removido; reabre no próximo ciclo
                    continue

                if vol_atual != ultimo_vol:
                    ser.write(f"V{vol_atual}\n".encode())
                    print(f"Sincronizando: {vol_atual}%")
                    ultimo_vol = vol_atual

            time.sleep(0.05)

        except (serial.SerialException, OSError):
            print("MynouPAD desconectado. Aguardando reconexão...")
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
