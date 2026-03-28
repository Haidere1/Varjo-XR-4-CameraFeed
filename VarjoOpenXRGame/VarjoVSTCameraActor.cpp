#include "VarjoVSTCameraActor.h"

#include "RHI.h"
#include "RHICommandList.h"
#include "RenderResource.h"

#include <Varjo.h>
#include <Varjo_datastream.h>
#include <Varjo_types_datastream.h>

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <d3d11.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

// ---------- Helpers for UE texture streaming ----------
static void FreeUpdateTextureData(uint8* SrcData, const FUpdateTextureRegion2D* Regions)
{
    FMemory::Free(SrcData);
    delete Regions;
}

static void UpdateTextureFromBGRA(UTexture2D* Tex, const TArray<uint8>& BGRA, int32 W, int32 H)
{
    if (!Tex || BGRA.Num() != W * H * 4) return;

    // Allocate heap copies because UpdateTextureRegions enqueues work on render thread
    uint8* SrcData = (uint8*)FMemory::Malloc(BGRA.Num());
    FMemory::Memcpy(SrcData, BGRA.GetData(), BGRA.Num());

    FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D(0, 0, 0, 0, W, H);

    Tex->UpdateTextureRegions(
        0,
        1,
        Region,
        W * 4,   // SrcPitch
        4,       // SrcBpp
        SrcData,
        FreeUpdateTextureData
    );
}
// -----------------------------------------------------

AVarjoVSTCameraActor::AVarjoVSTCameraActor()
{
    PrimaryActorTick.bCanEverTick = true;
}

void AVarjoVSTCameraActor::BeginPlay()
{
    Super::BeginPlay();

#if PLATFORM_WINDOWS
    InitVarjoSessionAndStream();
#endif
}

void AVarjoVSTCameraActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    ShutdownVarjoStreamAndSession();
    Super::EndPlay(EndPlayReason);
}

void AVarjoVSTCameraActor::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);

#if PLATFORM_WINDOWS
    if (bStreamRunning)
    {
        ProcessLatestBuffer_GameThread();
    }
#endif
}

bool AVarjoVSTCameraActor::InitVarjoSessionAndStream()
{
#if !PLATFORM_WINDOWS
    return false;
#else
    Session = varjo_SessionInit();
    if (!Session)
    {
        UE_LOG(LogTemp, Error, TEXT("VarjoVST: varjo_SessionInit failed"));
        return false;
    }

    const int32 Count = varjo_GetDataStreamConfigCount(Session);
    if (Count <= 0)
    {
        UE_LOG(LogTemp, Error, TEXT("VarjoVST: No datastream configs available"));
        ShutdownVarjoStreamAndSession();
        return false;
    }

    TArray<varjo_StreamConfig> Configs;
    Configs.SetNum(Count);
    varjo_GetDataStreamConfigs(Session, Configs.GetData(), Count);

    const varjo_StreamConfig* DistortedColorConf = nullptr;
    for (const varjo_StreamConfig& C : Configs)
    {
        if (C.streamType == varjo_StreamType_DistortedColor)
        {
            DistortedColorConf = &C;
            break;
        }
    }

    if (!DistortedColorConf)
    {
        UE_LOG(LogTemp, Error, TEXT("VarjoVST: DistortedColor stream not found"));
        ShutdownVarjoStreamAndSession();
        return false;
    }

    StreamId = DistortedColorConf->streamId;

    const int64 Channels = varjo_ChannelFlag_Left | varjo_ChannelFlag_Right;
    varjo_StartDataStream(Session, StreamId, Channels, &AVarjoVSTCameraActor::DataStreamFrameCallback, this);

    const varjo_Error Err = varjo_GetError(Session);
    if (Err != varjo_NoError)
    {
        UE_LOG(LogTemp, Error, TEXT("VarjoVST: varjo_StartDataStream error=%d"), (int32)Err);
        ShutdownVarjoStreamAndSession();
        return false;
    }

    bStreamRunning = true;
    UE_LOG(LogTemp, Log, TEXT("VarjoVST: Started DistortedColor datastream (id=%d)"), StreamId);
    return true;
#endif
}

void AVarjoVSTCameraActor::ShutdownVarjoStreamAndSession()
{
#if PLATFORM_WINDOWS
    if (Session && bStreamRunning && StreamId >= 0)
    {
        varjo_StopDataStream(Session, StreamId);
        bStreamRunning = false;
        StreamId = -1;
    }

    // Unlock any leftover locked buffers
    if (Session)
    {
        FScopeLock Lock(&BufferMutex);
        for (int64 BufferId : LockedBufferIds)
        {
            varjo_UnlockDataStreamBuffer(Session, (varjo_BufferId)BufferId);
        }
        LockedBufferIds.Reset();
    }

    if (Session)
    {
        varjo_SessionShutDown(Session);
        Session = nullptr;
    }
#endif
}

void AVarjoVSTCameraActor::DataStreamFrameCallback(const varjo_StreamFrame* Frame, varjo_Session* SessionCb, void* UserData)
{
    AVarjoVSTCameraActor* Self = reinterpret_cast<AVarjoVSTCameraActor*>(UserData);
    if (Self)
    {
        Self->OnDataStreamFrame(Frame, SessionCb);
    }
}

void AVarjoVSTCameraActor::OnDataStreamFrame(const varjo_StreamFrame* Frame, varjo_Session* InSession)
{
    if (!Frame || !InSession) return;
    if (Frame->type != varjo_StreamType_DistortedColor) return;

    const varjo_ChannelIndex Channel = bUseLeftChannel ? varjo_ChannelIndex_Left : varjo_ChannelIndex_Right;
    if (!(Frame->channels & (1ull << Channel))) return;
    if (!(Frame->dataFlags & varjo_DataFlag_Buffer)) return;

    const varjo_BufferId BufferId = varjo_GetBufferId(InSession, Frame->id, Frame->frameNumber, Channel);

    varjo_LockDataStreamBuffer(InSession, BufferId);

    {
        FScopeLock Lock(&BufferMutex);

        // Keep only newest 2 locked buffers. Unlock dropped ones immediately.
        constexpr int32 MaxQueued = 2;
        while (LockedBufferIds.Num() >= MaxQueued)
        {
            const int64 Old = LockedBufferIds[0];
            LockedBufferIds.RemoveAt(0);
            varjo_UnlockDataStreamBuffer(InSession, (varjo_BufferId)Old);
        }

        LockedBufferIds.Add((int64)BufferId);
    }
}

void AVarjoVSTCameraActor::ProcessLatestBuffer_GameThread()
{
#if !PLATFORM_WINDOWS
    return;
#else
    if (!Session) return;

    int64 Latest = 0;
    TArray<int64> ToUnlock;
    {
        FScopeLock Lock(&BufferMutex);
        if (LockedBufferIds.Num() == 0) return;

        Latest = LockedBufferIds.Last();

        // Everything else must be unlocked (we locked in callback thread)
        LockedBufferIds.Pop();              // remove latest from list
        ToUnlock = LockedBufferIds;         // copy remaining
        LockedBufferIds.Reset();            // clear queue
        LockedBufferIds.Add(Latest);        // keep latest only in local variable effectively
    }

    // Unlock older buffers we decided to drop
    for (int64 Old : ToUnlock)
    {
        varjo_UnlockDataStreamBuffer(Session, (varjo_BufferId)Old);
    }

    const varjo_BufferId BufferId = (varjo_BufferId)Latest;

    const varjo_BufferMetadata Meta = varjo_GetBufferMetadata(Session, BufferId);
    if (Meta.type != varjo_BufferType_CPU)
    {
        varjo_UnlockDataStreamBuffer(Session, BufferId);
        return;
    }

    void* CpuData = varjo_GetBufferCPUData(Session, BufferId);
    if (!CpuData)
    {
        varjo_UnlockDataStreamBuffer(Session, BufferId);
        return;
    }

    const int32 W = (int32)Meta.width;
    const int32 H = (int32)Meta.height;

    // IMPORTANT: rowStride can be 0 in some SDK builds; fall back to width if so.
    int32 Stride = (int32)Meta.rowStride;
    if (Stride <= 0) Stride = W; // NV12 Y plane is 1 byte/pixel

    if (!CameraTexture || W != LastWidth || H != LastHeight)
    {
        LastWidth = W;
        LastHeight = H;

        CameraTexture = UTexture2D::CreateTransient(W, H, PF_B8G8R8A8);
        CameraTexture->SRGB = true;
        CameraTexture->NeverStream = true;
        CameraTexture->MipGenSettings = TMGS_NoMipmaps;
        CameraTexture->Filter = TF_Bilinear;
        CameraTexture->UpdateResource(); // only once at creation

        UE_LOG(LogTemp, Log, TEXT("VarjoVST: Created CameraTexture %dx%d"), W, H);

        if (OutputRenderTarget)
        {
            OutputRenderTarget->InitAutoFormat(W, H);
            OutputRenderTarget->UpdateResourceImmediate(true);
        }
    }

    ConvertNV12ToBGRA8((const uint8*)CpuData, W, H, Stride, BGRABytes);

    // Unlock the buffer now that CpuData has been consumed
    varjo_UnlockDataStreamBuffer(Session, BufferId);

    // ---- FIXED UPLOAD PATH ----
    UpdateTextureFromBGRA(CameraTexture, BGRABytes, W, H);

    // Copy to RT if requested
    if (OutputRenderTarget && CameraTexture && CameraTexture->GetResource())
    {
        FTextureRenderTargetResource* RTRes = OutputRenderTarget->GameThread_GetRenderTargetResource();
        FTextureRHIRef SrcRHI = CameraTexture->GetResource()->TextureRHI;

        ENQUEUE_RENDER_COMMAND(CopyCameraTexToRT)(
            [RTRes, SrcRHI](FRHICommandListImmediate& RHICmdList)
            {
                if (!RTRes || !SrcRHI) return;
                FRHITexture* Dst = RTRes->GetRenderTargetTexture();
                if (!Dst) return;

                FRHICopyTextureInfo Info;
                RHICmdList.CopyTexture(SrcRHI, Dst, Info);
            });
    }
#endif
}

static FORCEINLINE uint8 ClampU8(int32 V)
{
    return (uint8)FMath::Clamp(V, 0, 255);
}

void AVarjoVSTCameraActor::ConvertNV12ToBGRA8(
    const uint8* NV12,
    int32 Width,
    int32 Height,
    int32 StrideBytes,
    TArray<uint8>& OutBGRA)
{
    const uint8* YPlane = NV12;
    const uint8* UVPlane = NV12 + (int64)StrideBytes * Height;

    OutBGRA.SetNumUninitialized(Width * Height * 4);

    for (int32 y = 0; y < Height; ++y)
    {
        const uint8* YRow = YPlane + (int64)StrideBytes * y;
        const uint8* UVRow = UVPlane + (int64)StrideBytes * (y / 2);

        for (int32 x = 0; x < Width; ++x)
        {
            const int32 Yv = (int32)YRow[x];
            const int32 UVIndex = (x / 2) * 2;
            const int32 Uv = (int32)UVRow[UVIndex + 0];
            const int32 Vv = (int32)UVRow[UVIndex + 1];

            const int32 C = Yv - 16;
            const int32 D = Uv - 128;
            const int32 E = Vv - 128;

            int32 R = (298 * C + 409 * E + 128) >> 8;
            int32 G = (298 * C - 100 * D - 208 * E + 128) >> 8;
            int32 B = (298 * C + 516 * D + 128) >> 8;

            const int32 Idx = (y * Width + x) * 4;
            OutBGRA[Idx + 0] = ClampU8(B);
            OutBGRA[Idx + 1] = ClampU8(G);
            OutBGRA[Idx + 2] = ClampU8(R);
            OutBGRA[Idx + 3] = 255;
        }
    }
}
