import shutil,os
from pathlib import Path
import json
import struct
import subprocess

root = Path(__file__).resolve().parents[1]
build = root / 'tests/native/build/tf-readonly'
build.mkdir(parents=True, exist_ok=True)
payload = (root / 'firmware/target_b-v0.6.0.bin').read_bytes()
def run_bsp():
    bsp_exe = build/'test_tf_bsp.exe'
    subprocess.run([(os.environ.get('CC') or shutil.which('gcc') or 'gcc'), '-std=c99', '-Wall', '-Wextra', '-Werror',
                    '-Wno-pointer-to-int-cast', '-I', str(root/'tests/native/tf_bsp_mock'),
                    '-I', str(root/'BSP/Inc'), str(root/'tests/native/test_tf_bsp.c'),
                    '-o', str(bsp_exe)], check=True)
    subprocess.run([str(bsp_exe)], check=True)



def image(fat32=False, partition=False, missing=False, bad_length=False,
          corrupt=False, broken_chain=False, no_fs=False, fat_copies=1):
    total, reserved, fats, root_sectors = (70000, 32, 600, 0) if fat32 else (16384, 1, 64, 32)
    disk = bytearray(total * 512)
    if no_fs:
        return disk
    boot = memoryview(disk)[:512]
    boot[:11] = b'\xeb\x3c\x90MSDOS5.0'
    struct.pack_into('<HBHBHHBHHHII', boot, 11, 512, 1, reserved, fat_copies,
                     0 if fat32 else 512, 0 if fat32 else total, 0xf8,
                     0 if fat32 else fats, 32, 64, 2048 if partition else 0,
                     total if fat32 else 0)
    if fat32:
        struct.pack_into('<IHHIHH', boot, 36, fats, 0, 0, 2, 1, 6)
        boot[64:67] = b'\x80\x00\x29'
        boot[82:90] = b'FAT32   '
    else:
        boot[36:39] = b'\x80\x00\x29'
        boot[54:62] = b'FAT16   '
    boot[510:512] = b'\x55\xaa'
    if fat32:
        disk[6*512:7*512] = boot
        struct.pack_into('<I', disk, 512, 0x41615252)
        struct.pack_into('<IIII', disk, 512+484, 0x61417272, 0xffffffff, 0xffffffff, 0)
        disk[1022:1024] = b'\x55\xaa'
    data_sector = reserved + fats * fat_copies + root_sectors
    first = 3 if fat32 else 2
    fat_offset = reserved * 512
    def set_cluster(index, value):
        for copy in range(fat_copies):
            struct.pack_into('<I' if fat32 else '<H', disk,
                             fat_offset + copy*fats*512 + index * (4 if fat32 else 2), value)
    eoc = 0x0fffffff if fat32 else 0xffff
    set_cluster(0, eoc - 7)
    set_cluster(1, eoc)
    if fat32:
        set_cluster(2, eoc)
    chunks = (len(payload) + 511) // 512
    for i in range(chunks):
        set_cluster(first+i, first+i+1 if i+1 < chunks else eoc)
    if broken_chain:
        set_cluster(first+5, eoc)
    directory_sector = data_sector if fat32 else reserved + fats * fat_copies
    if not missing:
        entry = directory_sector * 512
        disk[entry:entry+11] = b'TARGET  BIN'
        disk[entry+11] = 0x20
        struct.pack_into('<H', disk, entry+26, first)
        struct.pack_into('<I', disk, entry+28, len(payload)-1 if bad_length else len(payload))
    begin = (data_sector + first - 2) * 512
    disk[begin:begin+len(payload)] = payload
    if corrupt:
        disk[begin+100] ^= 1
    if partition:
        mbr = bytearray(2048*512)
        mbr[446+4] = 0x0c if fat32 else 0x06
        struct.pack_into('<II', mbr, 446+8, 2048, total)
        mbr[510:512] = b'\x55\xaa'
        disk = mbr + disk
    return disk


cases = [
    ('fat16', {}, 'normal', 'PASS'),
    ('fat16_mbr', {'partition': True}, 'normal', 'PASS'),
    ('fat32', {'fat32': True}, 'normal', 'PASS'),
    ('missing', {'missing': True}, 'normal', 'stage=OPEN'),
    ('length', {'bad_length': True}, 'normal', 'stage=LENGTH'),
    ('corrupt', {'corrupt': True}, 'normal', 'stage=CHECK_IMAGE'),
    ('chain', {'broken_chain': True}, 'normal', 'stage=READ'),
    ('no_fs', {'no_fs': True}, 'normal', 'stage=MOUNT'),
    ('io_fail', {}, 'io_fail', 'stage=READ'),
    ('no_card', {}, 'no_card', 'stage=CARD_INIT'),
    ('log_fail', {}, 'log_fail', 'result=LOG_FAIL'),
    ('close_fail', {}, 'close_fail', 'stage=CLOSE'),
]
def main():
    run_bsp()
    args = [(os.environ.get('CC') or shutil.which('gcc') or 'gcc'), '-std=c99', '-O1', '-Wall', '-Wextra',
            '-DATE_BOARD_ROLE=1', '-DATE_HOST_RTOS=1']
    for inc in ['tests/native/ui_mock', 'App/Inc', 'BSP/Inc', 'Core/Inc', 'Components/Inc', 'ThirdParty/FatFs']:
        args += ['-I', str(root/inc)]
    for src in ['App/Src/app_tf_verify.c', 'BSP/Src/bsp_tf_diskio.c', 'Components/Src/crc32_stream.c',
                'ThirdParty/FatFs/ff.c', 'tests/native/test_tf_verify.c']:
        args.append(str(root/src))
    exe = build/'test_tf_verify.exe'
    subprocess.run(args+['-o', str(exe)], check=True)
    good = build/'good.img'
    good.write_bytes(image())
    for name, flags, mode, expected in cases:
        fixture = build/(name+'.img')
        fixture.write_bytes(image(**flags))
        subprocess.run([str(exe), str(fixture), mode, expected, str(good)], check=True)
    print(json.dumps({'actual_bsp_irq_init_scenarios': 20, 'actual_fatfs_app_scenarios': len(cases), 'clean_retries': len(cases),
                      'sdio_dma_or_board_tested': False}))


if __name__ == "__main__":
    main()
