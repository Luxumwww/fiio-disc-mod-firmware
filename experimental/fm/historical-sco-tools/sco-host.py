import ctypes as c
from ctypes import wintypes as w
import math
from pathlib import Path
import sys


ADDRESS = 0x40D95AE38E35
SYSTEMTIME = w.WORD * 8


class DeviceInfo(c.Structure):
    _fields_ = [
        ("size", w.DWORD), ("address", c.c_uint64), ("device_class", w.ULONG),
        ("connected", w.BOOL), ("remembered", w.BOOL), ("authenticated", w.BOOL),
        ("last_seen", SYSTEMTIME), ("last_used", SYSTEMTIME),
        ("name", w.WCHAR * 248),
    ]


class DeviceSearch(c.Structure):
    _fields_ = [
        ("size", w.DWORD), ("authenticated", w.BOOL), ("remembered", w.BOOL),
        ("unknown", w.BOOL), ("connected", w.BOOL), ("inquiry", w.BOOL),
        ("timeout_multiplier", c.c_ubyte), ("radio", w.HANDLE),
    ]


class AuthRequest(c.Structure):
    _fields_ = [
        ("device", DeviceInfo), ("method", c.c_int), ("io", c.c_int),
        ("requirements", c.c_int), ("numeric", w.ULONG),
    ]


class AuthData(c.Union):
    _fields_ = [("numeric", w.ULONG), ("oob", c.c_ubyte * 32)]


class AuthResponse(c.Structure):
    _fields_ = [
        ("address", c.c_uint64), ("method", c.c_int), ("data", AuthData),
        ("negative", c.c_ubyte),
    ]


api = c.WinDLL("bthprops.cpl", use_last_error=True)
api.BluetoothFindFirstDevice.argtypes = [c.POINTER(DeviceSearch), c.POINTER(DeviceInfo)]
api.BluetoothFindFirstDevice.restype = w.HANDLE
api.BluetoothFindNextDevice.argtypes = [w.HANDLE, c.POINTER(DeviceInfo)]
api.BluetoothFindDeviceClose.argtypes = [w.HANDLE]
api.BluetoothAuthenticateDeviceEx.argtypes = [
    w.HWND, w.HANDLE, c.POINTER(DeviceInfo), c.c_void_p, c.c_int,
]
api.BluetoothAuthenticateDeviceEx.restype = w.DWORD
api.BluetoothRemoveDevice.argtypes = [c.POINTER(c.c_uint64)]
api.BluetoothRemoveDevice.restype = w.DWORD
callback_type = c.WINFUNCTYPE(w.BOOL, c.c_void_p, c.POINTER(AuthRequest))
api.BluetoothRegisterForAuthenticationEx.argtypes = [
    c.POINTER(DeviceInfo), c.POINTER(w.HANDLE), callback_type, c.c_void_p,
]
api.BluetoothRegisterForAuthenticationEx.restype = w.DWORD
api.BluetoothUnregisterAuthentication.argtypes = [w.HANDLE]
api.BluetoothSendAuthenticationResponseEx.argtypes = [w.HANDLE, c.POINTER(AuthResponse)]
api.BluetoothSendAuthenticationResponseEx.restype = w.DWORD


@callback_type
def confirm_test_device(context, request):
    request = request.contents
    if request.device.address != ADDRESS or request.method != 3:
        return False
    response = AuthResponse(address=ADDRESS, method=request.method)
    response.data.numeric = request.numeric
    status = api.BluetoothSendAuthenticationResponseEx(None, c.byref(response))
    print("Numeric comparison result", status, flush=True)
    return status == 0


def find(inquire):
    search = DeviceSearch(c.sizeof(DeviceSearch), True, True, True, True, inquire, 5, None)
    info = DeviceInfo(size=c.sizeof(DeviceInfo))
    handle = api.BluetoothFindFirstDevice(c.byref(search), c.byref(info))
    if not handle:
        raise OSError(c.get_last_error(), "Bluetooth enumeration failed")
    try:
        while True:
            if info.address == ADDRESS:
                return info
            if not api.BluetoothFindNextDevice(handle, c.byref(info)):
                raise LookupError("DISC controller not found")
    finally:
        api.BluetoothFindDeviceClose(handle)


def play():
    sys.path.insert(0, str(Path(__file__).with_name("sco-host-deps")))
    import array
    import sounddevice as sd

    def select(direction):
        matches = [
            (i, d) for i, d in enumerate(sd.query_devices())
            if d[f"max_{direction}_channels"] and "DISC-PCM-Test" in d["name"]
            and sd.query_hostapis(d["hostapi"])["name"] == "Windows WASAPI"
        ]
        if len(matches) != 1:
            raise RuntimeError(f"Expected one DISC {direction} endpoint, found {matches}")
        return matches[0]

    mic, mic_info = select("input")
    speaker, speaker_info = select("output")
    rate = int(speaker_info["default_samplerate"])
    with sd.RawInputStream(device=mic, samplerate=int(mic_info["default_samplerate"]),
                           channels=1, dtype="int16", callback=lambda *_: None):
        with sd.RawOutputStream(device=speaker, samplerate=rate, channels=1, dtype="int16") as stream:
            for _ in range(8):
                for freq in (500, 1000):
                    sound = array.array("h", (int(8000 * math.sin(2 * math.pi * freq * n / rate))
                                              for n in range(rate // 2)))
                    stream.write(sound)


mode = sys.argv[1]
if mode in ("find", "pair"):
    device = find(True)
    print(device.name, bool(device.remembered), bool(device.authenticated), flush=True)
    if mode == "pair":
        if device.remembered or device.authenticated:
            raise RuntimeError("DISC already paired, leave the existing pairing intact")
        registration = w.HANDLE()
        status = api.BluetoothRegisterForAuthenticationEx(
            c.byref(device), c.byref(registration), confirm_test_device, None)
        if status:
            raise c.WinError(status)
        try:
            status = api.BluetoothAuthenticateDeviceEx(None, None, c.byref(device), None, 4)
        finally:
            api.BluetoothUnregisterAuthentication(registration)
        if status:
            raise c.WinError(status)
elif mode == "forget":
    result = api.BluetoothRemoveDevice(c.byref(c.c_uint64(ADDRESS)))
    if result:
        raise c.WinError(result)
elif mode == "play":
    play()
