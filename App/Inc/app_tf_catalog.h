#ifndef APP_TF_CATALOG_H
#define APP_TF_CATALOG_H
#include <stdint.h>
#define APP_CATALOG_FILES 8U
#define APP_CATALOG_DIR_ITEMS 256U
#define APP_CATALOG_FILE_LIMIT 32768U
#define APP_CATALOG_BUDGET_MS 15000U
typedef enum { CAT_FILE_OK=0,CAT_FILE_SMALL,CAT_FILE_LIMIT,CAT_FILE_VECTOR,CAT_FILE_CHANGED,CAT_FILE_IO } AppCatalogFileStatus;
typedef enum { CAT_RESULT_NOT_RUN=0,CAT_RESULT_PASS,CAT_RESULT_FAILED,CAT_RESULT_REFUSED,CAT_RESULT_LOG_FAIL } AppCatalogResult;
typedef struct {
    char name[13];
    uint32_t bytes,read_bytes,crc,sp,reset;
    uint8_t read_complete,vectors_supported,fixed_match,status;
} AppCatalogFile;
typedef struct {
    uint32_t job_id,count,scanned,elapsed_ms,sd_error;
    uint8_t valid,limited,result,fatfs,file_close,dir_close;
    char stage[24];
    AppCatalogFile files[APP_CATALOG_FILES];
} AppTfCatalogReport;
uint8_t App_TfCatalogRun(void);
const char *App_TfCatalogResult(void);
void App_TfCatalogSnapshot(AppTfCatalogReport *report);
const char *App_TfCatalogFileStatus(uint8_t status);
#endif
