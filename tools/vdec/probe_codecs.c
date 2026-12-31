#include <stdio.h>
#include <string.h>
#include <media/NdkMediaCodec.h>
int main(int argc, char** argv) {
    const char* want = argc > 1 ? argv[1] : "OMX.MTK.VIDEO.DECODER.AVC";
    size_t n = 0; AMediaCodecList* l = AMediaCodecList_new();
    if (!l) { printf("list_new=NULL\n"); return 1; }
    // count via getCodecNameByIndex iterating
    for (size_t i = 0; ; i++) {
        char *name = NULL, *owner=NULL;
        media_status_t st = AMediaCodecList_getCodecNameByIndex(l, i, &name, &owner, NULL, NULL, NULL, NULL);
        if (st != AMEDIA_OK || !name) break;
        n++;
        if (strstr(name, "MTK") || strcmp(name, want)==0) printf("CODEC %zu: %s [%s]\n", i, name, owner?owner:"");
    }
    printf("total=%zu\n", n);
    return 0;
}
