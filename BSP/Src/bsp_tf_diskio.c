#include "ff.h"
#include "diskio.h"
#include "bsp_tf.h"

#if FF_FS_READONLY != 0 || FF_USE_MKFS != 0 || FF_USE_TRIM != 0
#error "TF fixed-file creation requires writable FatFs without formatting/TRIM."
#endif
DSTATUS disk_status(BYTE drive)
{return drive==0U && BSP_TfReady()!=0U ? 0U : STA_NOINIT;}
DSTATUS disk_initialize(BYTE drive)
{
    if (drive!=0U) {return STA_NOINIT;}
    if (!BSP_TfReady() && BSP_TfInit()!=HAL_OK) {return STA_NOINIT;}
    return 0U;
}
DRESULT disk_read(BYTE drive,BYTE *buffer,LBA_t sector,UINT count)
{
    if (drive!=0U || buffer==NULL || count==0U) {return RES_PARERR;}
    if (!BSP_TfReady()) {return RES_NOTRDY;}
    return BSP_TfRead(buffer,(uint32_t)sector,(uint32_t)count)==HAL_OK ? RES_OK : RES_ERROR;
}
DRESULT disk_write(BYTE drive,const BYTE *buffer,LBA_t sector,UINT count)
{
    if (drive!=0U || buffer==NULL || count==0U) {return RES_PARERR;}
    if (!BSP_TfReady()) {return RES_NOTRDY;}
    if (!BSP_TfWriteAllowed()) {return RES_WRPRT;}
    return BSP_TfWrite(buffer,(uint32_t)sector,(uint32_t)count)==HAL_OK ? RES_OK : RES_ERROR;
}
DRESULT disk_ioctl(BYTE drive,BYTE command,void *buffer)
{
    if (drive!=0U) {return RES_PARERR;}
    if (!BSP_TfReady()) {return RES_NOTRDY;}
    if (command==CTRL_SYNC) {return RES_OK;}
    if (buffer==NULL) {return RES_PARERR;}
    switch (command)
    {
        case GET_SECTOR_COUNT: *(LBA_t *)buffer=(LBA_t)BSP_TfBlocks();return RES_OK;
        case GET_SECTOR_SIZE: *(WORD *)buffer=BSP_TF_BLOCK_BYTES;return RES_OK;
        case GET_BLOCK_SIZE: *(DWORD *)buffer=1U;return RES_OK;
        default: return RES_PARERR;
    }
}
