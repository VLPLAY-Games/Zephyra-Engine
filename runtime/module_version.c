#include "zephyra/module_contract.h"
uint32_t Z_MODULE_VERSION_FN(void) { return ZEPHYRA_MODULE_ABI; }

const ZModuleContractV1 *Z_MODULE_QUERY_FN(void) {
    static const ZModuleContractV1 contract = Z_MODULE_CONTRACT_V1_INIT;
    return &contract;
}
