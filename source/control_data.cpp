// SPDX-License-Identifier: GPL-3.0-or-later
#include <control_data.hpp>

#include <initializer_list>

namespace control_data {

Result read(NsApplicationControlSource source, u64 id, NsApplicationControlData& data, u64& size)
{
    // The command of firmware 19. The older one refuses most Switch 2 titles.
    Result firstError = 0;
    for (const u8 edition : { 0, 1 }) // The game, then its Switch 2 Edition.
    {
        for (const u8 icon : { 0, 1 }) // 256x256, then 174x174.
        {
            data = {};
            size = 0;
            const Result rc = nsGetApplicationControlData2(source, id,
                &data, sizeof(data), icon, edition, &size, nullptr);
            if (R_SUCCEEDED(rc) && size >= sizeof(NacpStruct))
                return 0;
            if (R_FAILED(rc) && !firstError)
                firstError = rc;
        }
    }

    data = {};
    size = 0;
    const Result rc = nsGetApplicationControlData(source, id, &data, sizeof(data), &size);
    if (R_SUCCEEDED(rc) && size >= sizeof(NacpStruct))
        return 0;
    if (firstError)
        return firstError;
    return R_FAILED(rc) ? rc : MAKERESULT(Module_Libnx, LibnxError_BadInput);
}

} // namespace control_data
