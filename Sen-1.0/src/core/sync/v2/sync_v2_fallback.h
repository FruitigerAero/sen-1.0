#pragma once

namespace Sen::Core::Sync::V2 {

enum class FallbackTrigger { None, PullRejected211, ConfirmTimeoutAfterV2 };

inline FallbackTrigger decideFallback(int pullErrorCode, bool confirmTimedOut, bool sawSyncV2) {
    if (pullErrorCode == 211) return FallbackTrigger::PullRejected211;
    if (confirmTimedOut && sawSyncV2) return FallbackTrigger::ConfirmTimeoutAfterV2;
    return FallbackTrigger::None;
}

enum class V2BatchErrorAction { Fail, EmptyPartition, PartialBatch };

inline V2BatchErrorAction classifyV2BatchError(int batchType, int batchErr) {
    if (batchType == 1) {
        return batchErr == 502 ? V2BatchErrorAction::EmptyPartition : V2BatchErrorAction::PartialBatch;
    }
    return V2BatchErrorAction::Fail;
}

}
