import shutil,os
from pathlib import Path
import hashlib
import importlib.util
import json
import struct
import subprocess
import zlib

root = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('tf_images', root/'tools/test-tf-readonly.py')
images = importlib.util.module_from_spec(spec)
spec.loader.exec_module(images)
build = root/'tests/native/build/tf-make'
build.mkdir(parents=True, exist_ok=True)
keep = b'KEEP THIS FILE - USER DATA'


def fixture(*, fat32=False, existing=False, corrupt=False, length=False,
            temp_files=0, temp_readonly=False, full=False, target_dir=False,
            no_fs=False, partition=False, collision=False):
    disk = images.image(fat32=fat32, fat_copies=2, missing=not existing,
                        corrupt=corrupt, bad_length=length, no_fs=no_fs,
                        partition=partition)
    if no_fs:
        return disk, []
    offset = 2048*512 if partition else 0
    reserved = struct.unpack_from('<H', disk, offset+14)[0]
    fats = struct.unpack_from('<H', disk, offset+22)[0] or struct.unpack_from('<I', disk, offset+36)[0]
    roots = struct.unpack_from('<H', disk, offset+17)[0]//16
    data = offset//512 + reserved + 2*fats + roots
    directory = data if fat32 else offset//512+reserved+2*fats
    if collision:
        # A different image with the same CRC/vector/length must still be refused.
        changed = bytearray(images.payload)
        changed[100] ^= 1
        changed[-4:] = bytes(4)
        origin = zlib.crc32(changed)
        basis = {}
        for bit in range(32):
            trial = bytearray(changed)
            trial[-4+bit//8] ^= 1 << (bit % 8)
            value, mask = zlib.crc32(trial) ^ origin, 1 << bit
            while value:
                top = value.bit_length()-1
                if top not in basis:
                    basis[top] = value, mask
                    break
                value ^= basis[top][0]
                mask ^= basis[top][1]
        value, patch = zlib.crc32(images.payload) ^ origin, 0
        while value:
            top = value.bit_length()-1
            value ^= basis[top][0]
            patch ^= basis[top][1]
        changed[-4:] = patch.to_bytes(4, 'little')
        assert changed != images.payload and zlib.crc32(changed) == zlib.crc32(images.payload)
        start = (data+(3 if fat32 else 2)-2)*512
        disk[start:start+len(changed)] = changed
    protected = []
    def cluster(n, value):
        for copy in range(2):
            pos = offset+(reserved+copy*fats)*512+n*(4 if fat32 else 2)
            struct.pack_into('<I' if fat32 else '<H', disk, pos, value)
    end = 0x0fffffff if fat32 else 0xffff
    entry_index = 1 if existing else 0
    def entry(name, body, n, attributes=0x20):
        nonlocal entry_index
        where = directory*512+entry_index*32
        assert not fat32 or entry_index < 16
        disk[where:where+32] = bytes(32)
        disk[where:where+11] = name
        disk[where+11] = attributes
        struct.pack_into('<H', disk, where+26, n)
        struct.pack_into('<I', disk, where+28, len(body))
        start = (data+n-2)*512
        disk[start:start+len(body)] = body
        cluster(n, end)
        protected.extend([(where, bytes(disk[where:where+32])), (start, bytes(body))])
        entry_index += 1
    entry(b'KEEP    TXT', keep, 500)
    for n in range(temp_files):
        entry(f'AT{n:06d}TMP'.encode(), f'UNRELATED TEMP {n}'.encode(), 501+n,
              0x21 if temp_readonly else 0x20)
    if target_dir:
        pos = directory*512
        disk[pos+11] = 0x10
        struct.pack_into('<H', disk, pos+26, 200)
        struct.pack_into('<I', disk, pos+28, 0)
        cluster(200, end)
        protected.append((pos, bytes(disk[pos:pos+32])))
    if full:
        count = (len(disk)//512-data)
        for n in range(2, count+2):
            at = offset+reserved*512+n*(4 if fat32 else 2)
            value = struct.unpack_from('<I' if fat32 else '<H', disk, at)[0]
            if value == 0:
                cluster(n, end)
    return disk, protected


cases = [
    ('fat16_new', {}, 'normal', 'PASS', 'WRITE'),
    ('fat32_new', {'fat32': True}, 'normal', 'PASS', 'WRITE'),
    ('fat32_mbr', {'fat32': True, 'partition': True}, 'normal', 'PASS', 'WRITE'),
    ('already_ready', {'existing': True}, 'normal', 'PASS', 'ZERO'),
    ('different', {'existing': True, 'corrupt': True}, 'normal', 'stage=EXISTS_DIFFERENT', 'ZERO'),
    ('crc_collision', {'existing': True, 'collision': True}, 'collision', 'stage=EXISTS_DIFFERENT', 'ZERO'),
    ('bad_length', {'existing': True, 'length': True}, 'normal', 'stage=EXISTS_DIFFERENT', 'ZERO'),
    ('target_dir', {'existing': True, 'target_dir': True}, 'normal', 'stage=TARGET_IS_DIR', 'ZERO'),
    ('temp_collision', {'temp_files': 1}, 'normal', 'PASS', 'WRITE'),
    ('readonly_temp', {'temp_files': 1, 'temp_readonly': True}, 'normal', 'PASS', 'WRITE'),
    ('temp_exhausted', {'temp_files': 32}, 'normal', 'stage=NO_TEMP_SLOT', 'ZERO'),
    ('full', {'full': True}, 'normal', 'stage=WRITE_SHORT', 'ANY'),
    ('source_bad', {}, 'source_bad', 'stage=SOURCE', 'ZERO'),
    ('no_card', {}, 'no_card', 'stage=CARD_INIT', 'ZERO'),
    ('no_fs', {'no_fs': True}, 'no_fs', 'stage=MOUNT', 'ZERO'),
    ('write_fail', {}, 'write_fail', 'stage=WRITE', 'ANY'),
    ('mid_write_fail', {}, 'mid_write_fail', 'stage=WRITE', 'WRITE'),
    ('sync_fail', {}, 'sync_fail', 'stage=SYNC', 'WRITE'),
    ('close_fail', {}, 'close_fail', 'stage=CLOSE', 'WRITE'),
    ('stage_corrupt', {}, 'stage_corrupt', 'stage=CHECK_IMAGE', 'WRITE'),
    ('rename_fail', {}, 'rename_fail', 'stage=PUBLISH', 'WRITE'),
    ('publish_race', {}, 'publish_race', 'stage=PUBLISH_EXISTS', 'WRITE'),
    ('final_corrupt', {}, 'final_corrupt', 'stage=CHECK_IMAGE', 'WRITE'),
    ('log_prewrite', {}, 'log_prewrite', 'stage=LOG_BEFORE_WRITE', 'ZERO'),
    ('log_midwrite', {}, 'log_midwrite', 'result=LOG_FAIL', 'WRITE'),
]
args = [(os.environ.get('CC') or shutil.which('gcc') or 'gcc'), '-std=c99', '-O1', '-Wall', '-Wextra',
        '-DATE_BOARD_ROLE=1', '-DATE_HOST_RTOS=1']
for inc in ['tests/native/ui_mock', 'App/Inc', 'BSP/Inc', 'Core/Inc', 'Components/Inc', 'ThirdParty/FatFs']:
    args += ['-I', str(root/inc)]
for source in ['App/Src/app_tf_prepare.c', 'App/Src/app_tf_verify.c', 'BSP/Src/bsp_tf_diskio.c',
               'Components/Src/crc32_stream.c', 'ThirdParty/FatFs/ff.c', 'tests/native/test_tf_prepare.c']:
    args.append(str(root/source))
exe = build/'test_tf_prepare.exe'
subprocess.run(args+['-Wl,--wrap=f_sync,--wrap=f_close,--wrap=f_read,--wrap=f_rename', '-o', str(exe)], check=True)
records = []
for name, flags, mode, expected, writes in cases:
    disk, protected = fixture(**flags)
    path = build/(name+'.img')
    path.write_bytes(disk)
    before = hashlib.sha256(disk).hexdigest()
    retry = build/'retry.img'
    retry.write_bytes(fixture()[0])
    print('CASE '+name, flush=True)
    subprocess.run([str(exe), str(path), mode, expected, writes, str(retry)], check=True)
    after = path.read_bytes()
    if writes == 'ZERO':
        assert hashlib.sha256(after).hexdigest() == before, name
    for start, body in protected:
        assert after[start:start+len(body)] == body, (name, start)
    records.append({'case': name, 'result': 'PASS', 'protected_regions': len(protected),
                    'no_media_change_required': writes == 'ZERO'})
print(json.dumps({'actual_fatfs_make_cases': len(records), 'cases': records,
                  'board_or_real_card_tested': False}))
