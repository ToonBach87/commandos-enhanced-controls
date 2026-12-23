"""Print PE header, sections, imports, version info and entropy for a PE file (read-only)."""
import sys, math, hashlib, pefile, collections

def entropy(b):
    if not b: return 0.0
    c = collections.Counter(b); n = len(b)
    return -sum(v/n*math.log2(v/n) for v in c.values())

path = sys.argv[1]
data = open(path, 'rb').read()
pe = pefile.PE(data=data)
print('file', path, 'size', len(data), 'sha256', hashlib.sha256(data).hexdigest())
fh, oh = pe.FILE_HEADER, pe.OPTIONAL_HEADER
print('machine %#x timestamp %d (%s)' % (fh.Machine, fh.TimeDateStamp, pefile.time.strftime('%Y-%m-%d %H:%M:%S', pefile.time.gmtime(fh.TimeDateStamp))))
print('imagebase %#x entry_rva %#x subsystem %d linker %d.%d os %d.%d checksum %#x dllchars %#x' % (
    oh.ImageBase, oh.AddressOfEntryPoint, oh.Subsystem, oh.MajorLinkerVersion, oh.MinorLinkerVersion,
    oh.MajorOperatingSystemVersion, oh.MinorOperatingSystemVersion, oh.CheckSum, oh.DllCharacteristics))
print('reloc dir size', oh.DATA_DIRECTORY[5].Size, 'debug dir size', oh.DATA_DIRECTORY[6].Size, 'tls', oh.DATA_DIRECTORY[9].Size)
for s in pe.sections:
    print('section %-8s va %#08x vsize %#08x raw %#08x rawsize %#08x chars %#010x entropy %.2f' % (
        s.Name.rstrip(b'\0').decode(errors='replace'), s.VirtualAddress, s.Misc_VirtualSize,
        s.PointerToRawData, s.SizeOfRawData, s.Characteristics, entropy(s.get_data())))
if hasattr(pe, 'DIRECTORY_ENTRY_IMPORT'):
    for imp in pe.DIRECTORY_ENTRY_IMPORT:
        names = [ (i.name.decode() if i.name else 'ord%d' % i.ordinal) for i in imp.imports ]
        print('IMPORT', imp.dll.decode(), len(names), ' '.join(names))
if hasattr(pe, 'FileInfo'):
    for fi in pe.FileInfo:
        for e in fi:
            if hasattr(e, 'StringTable'):
                for st in e.StringTable:
                    for k, v in st.entries.items(): print('VERSION', k.decode(), '=', v.decode())
if hasattr(pe, 'DIRECTORY_ENTRY_EXPORT'):
    print('EXPORTS', [e.name for e in pe.DIRECTORY_ENTRY_EXPORT.symbols])
