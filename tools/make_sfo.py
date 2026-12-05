"""Write PARAM.SFO with keys sorted (the XMB shows 'corrupted data' if they are not)."""
import struct, sys
def sfo(entries):
    keys = sorted(entries)
    ktab = b''; dtab = b''; idx = b''
    for k in keys:
        v = entries[k]
        if isinstance(v, int): data, fmt, ln, mx = struct.pack('<I', v), 0x0404, 4, 4
        else:
            raw = v.encode() + b'\0'; mx = (len(raw) + 3) & ~3
            data, fmt, ln = raw.ljust(mx, b'\0'), 0x0204, len(raw)
        idx += struct.pack('<HHIII', len(ktab), fmt, ln, mx, len(dtab))
        ktab += k.encode() + b'\0'; dtab += data
    kstart = 20 + len(idx)
    ktab = ktab.ljust((len(ktab) + 3) & ~3, b'\0')
    dstart = kstart + len(ktab)
    return struct.pack('<4sIIII', b'\0PSF', 0x0101, kstart, dstart, len(keys)) + idx + ktab + dtab
open(sys.argv[1], 'wb').write(sfo({
    'BOOTABLE': 1, 'CATEGORY': 'MG', 'DISC_ID': 'UCJS10041', 'DISC_VERSION': '1.00',
    'MEMSIZE': 1, 'PARENTAL_LEVEL': 1, 'PSP_SYSTEM_VER': '1.00', 'REGION': 32768,
    'TITLE': 'Musify', 'APP_VER': '01.00'}))
