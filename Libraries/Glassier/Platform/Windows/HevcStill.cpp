#include "../HevcStill.h"

#include <windows.h>
// After windows.h.
#include <codecapi.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mftransform.h>
#include <wrl/client.h>

#include <cstdio>
#include <cstring>

namespace Glassier {

namespace {

using Microsoft::WRL::ComPtr;

// Media Foundation and COM for one call.
struct MediaScope {
    //@own: started here
    MediaScope() : com(CoInitializeEx(nullptr, COINIT_MULTITHREADED)), media(MFStartup(MF_VERSION, MFSTARTUP_LITE)) {}
    //@own: what was started, stopped
    ~MediaScope() {
        if (SUCCEEDED(media)) MFShutdown();
        if (SUCCEEDED(com)) CoUninitialize();
    }
    MediaScope(const MediaScope&) = delete;
    MediaScope& operator=(const MediaScope&) = delete;
    HRESULT com, media;
};

//@own: the first software HEVC decoder Windows lists (the HEVC Video Extensions')
HRESULT MakeDecoder(ComPtr<IMFTransform>& decoder) {
    const MFT_REGISTER_TYPE_INFO input {MFMediaType_Video, MFVideoFormat_HEVC};
    IMFActivate** found = nullptr;
    UINT32 count = 0;
    HRESULT hr = MFTEnumEx(MFT_CATEGORY_VIDEO_DECODER, MFT_ENUM_FLAG_SYNCMFT | MFT_ENUM_FLAG_LOCALMFT | MFT_ENUM_FLAG_SORTANDFILTER, &input, nullptr, &found, &count);
    if (SUCCEEDED(hr)) hr = count == 0 ? MF_E_TOPO_CODEC_NOT_FOUND : found[0]->ActivateObject(IID_IMFTransform, reinterpret_cast<void**>(decoder.GetAddressOf()));
    for (UINT32 i = 0; i < count; ++i) found[i]->Release();
    CoTaskMemFree(found);
    return hr;
}

//@own: NV12 chosen among the decoder's outputs
HRESULT ChooseNv12(IMFTransform* decoder) {
    for (DWORD i = 0;; ++i) {
        ComPtr<IMFMediaType> type;
        const HRESULT hr = decoder->GetOutputAvailableType(0, i, &type);
        if (FAILED(hr)) return hr;
        GUID format {};
        if (SUCCEEDED(type->GetGUID(MF_MT_SUBTYPE, &format)) && format == MFVideoFormat_NV12) return decoder->SetOutputType(0, type.Get(), 0);
    }
}

//@own: the sample's two planes without their padding
HRESULT CopyPlanes(IMFTransform* decoder, IMFSample* sample, int width, int height, HevcPlanes& out) {
    ComPtr<IMFMediaType> type;
    HRESULT hr = decoder->GetOutputCurrentType(0, &type);
    if (FAILED(hr)) return hr;
    UINT32 codedWidth = 0, codedHeight = 0, stride = 0;
    if (FAILED(hr = MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &codedWidth, &codedHeight))) return hr;
    if (FAILED(type->GetUINT32(MF_MT_DEFAULT_STRIDE, &stride))) stride = codedWidth;
    ComPtr<IMFMediaBuffer> buffer;
    if (FAILED(hr = sample->ConvertToContiguousBuffer(&buffer))) return hr;
    BYTE* bytes = nullptr;
    DWORD length = 0;
    if (FAILED(hr = buffer->Lock(&bytes, nullptr, &length))) return hr;
    const auto w = static_cast<std::size_t>(width), h = static_cast<std::size_t>(height);
    const bool fits = codedWidth >= w && codedHeight >= h && length >= std::size_t {stride} * codedHeight * 3 / 2;
    if (fits) {
        out.luma.resize(w * h), out.chroma.resize(w * (h / 2));
        for (std::size_t y = 0; y < h; ++y) std::memcpy(out.luma.data() + y * w, bytes + y * stride, w);
        for (std::size_t y = 0; y < h / 2; ++y) std::memcpy(out.chroma.data() + y * w, bytes + (codedHeight + y) * stride, w);
    }
    buffer->Unlock();
    return fits ? S_OK : MF_E_BUFFERTOOSMALL;
}

} // namespace

//@own: one still through Media Foundation's decoder: the stream, the drain, the picture
bool DecodeHevcStill(std::span<const std::uint8_t> stream, int width, int height, HevcPlanes* planes, std::string* error) {
    const auto fail = [&](const char* call, HRESULT hr) {
        char text[96];
        std::snprintf(text, sizeof(text), "%s failed: 0x%08lX", call, static_cast<unsigned long>(hr));
        if (error != nullptr) *error = text;
        return false;
    };
    const MediaScope scope;
    if (FAILED(scope.media)) return fail("MFStartup", scope.media);
    ComPtr<IMFTransform> decoder;
    HRESULT hr = MakeDecoder(decoder);
    if (FAILED(hr)) return fail("the HEVC decoder (HEVC Video Extensions)", hr);
    ComPtr<IMFMediaType> input;
    if (FAILED(hr = MFCreateMediaType(&input)) || FAILED(hr = input->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video)) || FAILED(hr = input->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_HEVC)) ||
        FAILED(hr = MFSetAttributeSize(input.Get(), MF_MT_FRAME_SIZE, static_cast<UINT32>(width), static_cast<UINT32>(height))) || FAILED(hr = decoder->SetInputType(0, input.Get(), 0)))
        return fail("SetInputType(HEVC)", hr);
    if (FAILED(hr = ChooseNv12(decoder.Get()))) return fail("SetOutputType(NV12)", hr);
    decoder->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
    decoder->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);
    ComPtr<IMFSample> sample;
    ComPtr<IMFMediaBuffer> buffer;
    BYTE* bytes = nullptr;
    const auto size = static_cast<DWORD>(stream.size());
    if (FAILED(hr = MFCreateSample(&sample)) || FAILED(hr = MFCreateMemoryBuffer(size, &buffer)) || FAILED(hr = buffer->Lock(&bytes, nullptr, nullptr))) return fail("MFCreateMemoryBuffer", hr);
    std::memcpy(bytes, stream.data(), stream.size());
    buffer->Unlock();
    buffer->SetCurrentLength(size);
    sample->AddBuffer(buffer.Get());
    sample->SetSampleTime(0);
    sample->SetSampleDuration(1);
    if (FAILED(hr = decoder->ProcessInput(0, sample.Get(), 0))) return fail("ProcessInput", hr);
    decoder->ProcessMessage(MFT_MESSAGE_NOTIFY_END_OF_STREAM, 0);
    decoder->ProcessMessage(MFT_MESSAGE_COMMAND_DRAIN, 0);
    // A change of format comes first, then the picture.
    for (int tries = 0; tries < 8; ++tries) {
        MFT_OUTPUT_STREAM_INFO info {};
        if (FAILED(hr = decoder->GetOutputStreamInfo(0, &info))) return fail("GetOutputStreamInfo", hr);
        MFT_OUTPUT_DATA_BUFFER output {};
        ComPtr<IMFSample> made;
        if ((info.dwFlags & (MFT_OUTPUT_STREAM_PROVIDES_SAMPLES | MFT_OUTPUT_STREAM_CAN_PROVIDE_SAMPLES)) == 0) {
            ComPtr<IMFMediaBuffer> into;
            if (FAILED(hr = MFCreateSample(&made)) || FAILED(hr = MFCreateAlignedMemoryBuffer(info.cbSize, MF_16_BYTE_ALIGNMENT, &into))) return fail("MFCreateSample", hr);
            made->AddBuffer(into.Get());
            output.pSample = made.Get();
        }
        DWORD status = 0;
        hr = decoder->ProcessOutput(0, 1, &output, &status);
        if (output.pEvents != nullptr) output.pEvents->Release();
        if (made == nullptr && output.pSample != nullptr) made.Attach(output.pSample);
        if (hr == MF_E_TRANSFORM_STREAM_CHANGE) {
            if (FAILED(hr = ChooseNv12(decoder.Get()))) return fail("SetOutputType(NV12)", hr);
            continue;
        }
        if (FAILED(hr)) return fail("ProcessOutput", hr);
        hr = CopyPlanes(decoder.Get(), made.Get(), width, height, *planes);
        return SUCCEEDED(hr) || fail("the decoded picture", hr);
    }
    return fail("ProcessOutput", MF_E_TRANSFORM_NEED_MORE_INPUT);
}

} // namespace Glassier
