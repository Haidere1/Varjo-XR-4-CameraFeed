#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "VarjoVSTCameraActor.generated.h"

//Varjo forward decl
struct varjo_Session;
struct varjo_StreamFrame;

UCLASS()
class VARJOOPENXRGAME_API AVarjoVSTCameraActor : public AActor
{
    GENERATED_BODY()

public:
    AVarjoVSTCameraActor();

    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

    // Latest camera frame as a texture (sample in materials/widgets)
    UPROPERTY(BlueprintReadOnly, Category = "Varjo|VST")
    UTexture2D* CameraTexture = nullptr;

    // Optional: copy the camera texture into this RenderTarget each frame
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Varjo|VST")
    UTextureRenderTarget2D* OutputRenderTarget = nullptr;

    // Use left or right camera stream
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Varjo|VST")
    bool bUseLeftChannel = true;

private:
    bool InitVarjoSessionAndStream();
    void ShutdownVarjoStreamAndSession();

    // Varjo callback trampoline
    static void DataStreamFrameCallback(const varjo_StreamFrame* Frame, varjo_Session* Session, void* UserData);
    void OnDataStreamFrame(const varjo_StreamFrame* Frame, varjo_Session* Session);

    // Process queued buffers on game thread
    void ProcessLatestBuffer_GameThread();

    // NV12 -> BGRA8 conversion (simple CPU reference implementation)
    static void ConvertNV12ToBGRA8(
        const uint8* NV12,
        int32 Width,
        int32 Height,
        int32 StrideBytes,
        TArray<uint8>& OutBGRA
    );

private:
    // Varjo
    varjo_Session* Session = nullptr;
    int32 StreamId = -1;
    bool bStreamRunning = false;

    // Buffer queue from Varjo worker thread -> game thread
    FCriticalSection BufferMutex;
    TArray<int64> LockedBufferIds; // varjo_BufferId is typically int64-like; keep it opaque
    int32 LastWidth = 0;
    int32 LastHeight = 0;

    // CPU staging for upload
    TArray<uint8> BGRABytes;
};
