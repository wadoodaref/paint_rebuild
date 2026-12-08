#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "share_win.h"

#ifdef _MSC_VER
#include <unknwn.h>
#include <shobjidl_core.h>

#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.h>

bool ShareFile(void* window, const std::wstring& path) {
    using namespace winrt::Windows::ApplicationModel::DataTransfer;
    using namespace winrt::Windows::Foundation;
    using namespace winrt::Windows::Storage;
    static DataTransferManager manager{nullptr};
    static winrt::event_token token{};
    try {
        const HWND hwnd = static_cast<HWND>(window);
        const auto interop = winrt::get_activation_factory<DataTransferManager, IDataTransferManagerInterop>();
        if (manager) manager.DataRequested(token);   // drop the handler of the previous share
        manager = nullptr;
        winrt::check_hresult(interop->GetForWindow(hwnd, winrt::guid_of<DataTransferManager>(),
                                                   winrt::put_abi(manager)));
        token = manager.DataRequested([path](auto&&, DataRequestedEventArgs const& args) {
            const DataRequest request = args.Request();
            const DataPackage data = request.Data();
            data.Properties().Title(path.substr(path.find_last_of(L'\\') + 1));
            const DataRequestDeferral deferral = request.GetDeferral();
            StorageFile::GetFileFromPathAsync(path).Completed(
                [data, deferral](IAsyncOperation<StorageFile> const& file, AsyncStatus status) {
                    if (status == AsyncStatus::Completed)
                        data.SetStorageItems(winrt::single_threaded_vector<IStorageItem>({file.GetResults()}));
                    deferral.Complete();
                });
        });
        winrt::check_hresult(interop->ShowShareUIForWindow(hwnd));
        return true;
    } catch (const winrt::hresult_error&) {
        return false;
    }
}
#else
// The Windows share sheet needs C++/WinRT, which only the MSVC build has.
bool ShareFile(void*, const std::wstring&) { return false; }
#endif
