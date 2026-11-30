// Native Win32 / C++/WinRT, unpaired BLE JK02 monitor. Windows 10 1703+.
#define NOMINMAX
#include <windows.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Devices.Bluetooth.h>
#include <winrt/Windows.Devices.Bluetooth.Advertisement.h>
#include <winrt/Windows.Devices.Bluetooth.GenericAttributeProfile.h>
#include <winrt/Windows.Storage.Streams.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cwchar>
#include <cwctype>
#include <stdexcept>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
using namespace winrt;
using namespace Windows::Devices::Bluetooth;
using namespace Windows::Devices::Bluetooth::Advertisement;
using namespace Windows::Devices::Bluetooth::GenericAttributeProfile;
using namespace Windows::Storage::Streams;
using namespace std::chrono_literals;
using Clock=std::chrono::steady_clock;
static const guid svc{0xffe0,0,0x1000,{0x80,0,0,0x80,0x5f,0x9b,0x34,0xfb}};
static const guid chr{0xffe1,0,0x1000,{0x80,0,0,0x80,0x5f,0x9b,0x34,0xfb}};
struct Device { uint64_t address{}; BluetoothAddressType type{}; std::wstring name; bool likely{}; };
struct Reading { int soc{},cells{},delta{}; double v{},a{},remaining{},capacity{},avg{},limit{}; };
struct Shared { std::mutex mutex; std::wstring status=L"Ready"; Reading r{}; bool valid=false; Clock::time_point last{}; std::vector<Device> devices; };
static Shared shared;
static std::atomic<bool> stop{false}; static std::thread job;
static HWND window,combo,scanButton,connectButton,pinButton,statusLabel,labels[8],footer;
static HFONT font,large; static HBRUSH brush; static bool monitoring=false,pinned=true,busy=false;
static constexpr UINT DONE=WM_APP+1;
static void status(std::wstring s,bool clear=true){std::lock_guard<std::mutex> g(shared.mutex);shared.status=std::move(s);if(clear)shared.valid=false;}
static uint16_t u16(const std::vector<uint8_t>&f,size_t i){return uint16_t(f[i])|(uint16_t(f[i+1])<<8);}
static uint32_t u32(const std::vector<uint8_t>&f,size_t i){return uint32_t(u16(f,i))|(uint32_t(u16(f,i+2))<<16);}
struct Parser {
 std::mutex mutex; std::vector<uint8_t> buf; double charge{},discharge{}; Clock::time_point last=Clock::now(); std::atomic<bool> alive{true};
 void feed(const IBuffer& b){
  auto reader=DataReader::FromBuffer(b);std::vector<uint8_t> bytes(reader.UnconsumedBufferLength()); reader.ReadBytes(bytes);
  std::lock_guard<std::mutex> guard(mutex);if(!alive)return;buf.insert(buf.end(),bytes.begin(),bytes.end());
  const std::array<uint8_t,4> h{0x55,0xaa,0xeb,0x90};
  while(true){auto p=std::search(buf.begin(),buf.end(),h.begin(),h.end());if(p==buf.end()){if(buf.size()>3)buf.erase(buf.begin(),buf.end()-3);break;}buf.erase(buf.begin(),p);if(buf.size()<300)break;unsigned sum=0;for(size_t i=0;i<299;i++)sum+=buf[i];if(uint8_t(sum)!=buf[299]||buf[4]<1||buf[4]>3){buf.erase(buf.begin());continue;}
   if(buf[4]==1){double c=u32(buf,50)/1000.0,d=u32(buf,62)/1000.0;if(c>0&&c<=2000)charge=c;if(d>0&&d<=2000)discharge=d;}
   if(buf[4]==2){Reading r;unsigned mask=u32(buf,70);int sumv=0,low=65535,high=0;bool ok=true;for(int i=0;i<32;i++)if(mask&(1u<<i)){int v=u16(buf,6+2*i);if(v<100||v>5500)ok=false;sumv+=v;low=std::min(low,v);high=std::max(high,v);r.cells++;}r.soc=buf[173];r.v=u32(buf,150)/1000.0;r.a=static_cast<int32_t>(u32(buf,158))/1000.0;r.remaining=u32(buf,174)/1000.0;r.capacity=u32(buf,178)/1000.0;r.limit=r.a>=0?charge:discharge;if(ok&&r.cells&&r.soc<=100&&r.v>0&&r.v<=180&&r.capacity>0&&std::abs(sumv/1000.0-r.v)<=std::max(2.0,r.v*.08)){r.avg=sumv/1000.0/r.cells;r.delta=high-low;last=Clock::now();std::lock_guard<std::mutex> g(shared.mutex);shared.r=r;shared.last=last;shared.valid=true;shared.status=L"Bluetooth connected | LIVE";}}
   buf.erase(buf.begin(),buf.begin()+300);
  }
 }
 Clock::time_point lastSeen(){std::lock_guard<std::mutex> g(mutex);return last;}
};
static bool waitStop(int ms){for(int i=0;i<ms&&!stop;i+=100)std::this_thread::sleep_for(100ms);return stop;}
static std::wstring addressText(uint64_t a){wchar_t s[24];swprintf_s(s,L"%02llX:%02llX:%02llX:%02llX:%02llX:%02llX",(a>>40)&255,(a>>32)&255,(a>>24)&255,(a>>16)&255,(a>>8)&255,a&255);return s;}
struct ScanData {std::mutex mutex; std::map<uint64_t,Device> seen;};
static void scan(){
 status(L"Scanning unpaired BLE devices..."); auto state=std::make_shared<ScanData>();
 BluetoothLEAdvertisementWatcher watcher;watcher.ScanningMode(BluetoothLEScanningMode::Active);
 auto token=watcher.Received([state](auto const&,BluetoothLEAdvertisementReceivedEventArgs const&e){try{auto ad=e.Advertisement();std::wstring n=ad.LocalName().c_str();bool likely=false;for(auto const&u:ad.ServiceUuids())if(u==svc)likely=true;std::wstring upper=n;for(auto &c:upper)c=static_cast<wchar_t>(towupper(c));if(upper.rfind(L"JK",0)==0||upper.rfind(L"BMS",0)==0||upper.rfind(L"JIKONG",0)==0)likely=true;std::lock_guard<std::mutex> g(state->mutex);auto &d=state->seen[e.BluetoothAddress()];d.address=e.BluetoothAddress();d.type=e.BluetoothAddressType();if(!n.empty())d.name=n;d.likely=d.likely||likely;}catch(...){} });
 watcher.Start();waitStop(7000);watcher.Stop();watcher.Received(token);
 std::vector<Device> found;{std::lock_guard<std::mutex> g(state->mutex);for(auto &p:state->seen)found.push_back(p.second);}std::sort(found.begin(),found.end(),[](auto&a,auto&b){if(a.likely!=b.likely)return a.likely>b.likely;return a.name<b.name;});{std::lock_guard<std::mutex> g(shared.mutex);shared.devices=std::move(found);shared.status=shared.devices.empty()?L"No BLE devices found. Scan again.":L"Select your JK BMS, then Connect.";}
}
static void request(GattCharacteristic const& c,uint8_t reg){if(reg!=0x96&&reg!=0x97)throw std::runtime_error("Not a monitoring request");std::array<uint8_t,20> bytes{};bytes[0]=0xaa;bytes[1]=0x55;bytes[2]=0x90;bytes[3]=0xeb;bytes[4]=reg;for(int i=0;i<19;i++)bytes[19]+=bytes[i];DataWriter w;w.WriteBytes(bytes);auto prop=c.CharacteristicProperties();auto opt=(prop&GattCharacteristicProperties::WriteWithoutResponse)==GattCharacteristicProperties::WriteWithoutResponse?GattWriteOption::WriteWithoutResponse:GattWriteOption::WriteWithResponse;if(c.WriteValueAsync(w.DetachBuffer(),opt).get()!=GattCommunicationStatus::Success)throw std::runtime_error("BLE read request failed");}
static void monitor(Device d){while(!stop){BluetoothLEDevice dev{nullptr};GattDeviceService service{nullptr};GattCharacteristic c{nullptr};event_token token{};bool subscribed=false;auto p=std::make_shared<Parser>();try{
 status(L"Connecting directly via BLE...");dev=BluetoothLEDevice::FromBluetoothAddressAsync(d.address,d.type).get();if(!dev)throw std::runtime_error("Device not reachable; rescan");auto ss=dev.GetGattServicesForUuidAsync(svc,BluetoothCacheMode::Uncached).get();if(ss.Status()!=GattCommunicationStatus::Success||ss.Services().Size()==0)throw std::runtime_error("FFE0 service unavailable");service=ss.Services().GetAt(0);auto cs=service.GetCharacteristicsForUuidAsync(chr,BluetoothCacheMode::Uncached).get();if(cs.Status()!=GattCommunicationStatus::Success||cs.Characteristics().Size()==0)throw std::runtime_error("FFE1 characteristic unavailable");c=cs.Characteristics().GetAt(0);token=c.ValueChanged([p](auto const&,GattValueChangedEventArgs const&e){try{p->feed(e.CharacteristicValue());}catch(...){} });subscribed=true;auto prop=c.CharacteristicProperties();auto mode=(prop&GattCharacteristicProperties::Notify)==GattCharacteristicProperties::Notify?GattClientCharacteristicConfigurationDescriptorValue::Notify:GattClientCharacteristicConfigurationDescriptorValue::Indicate;if(c.WriteClientCharacteristicConfigurationDescriptorAsync(mode).get()!=GattCommunicationStatus::Success)throw std::runtime_error("Cannot subscribe to notifications");status(L"Waiting for live battery readings...");request(c,0x97);if(!waitStop(700))request(c,0x96);auto lastRequest=Clock::now();while(!stop){if(waitStop(1000))break;auto now=Clock::now(),last=p->lastSeen();if(now-last>20s)throw std::runtime_error("No valid JK02 packets");if(now-last>5s&&now-lastRequest>5s){request(c,0x96);lastRequest=now;}}
 }catch(hresult_error const&e){if(!stop)status(std::wstring(e.message().c_str())+L" | retrying");}catch(std::exception const&e){if(!stop){std::string s=e.what();status(std::wstring(s.begin(),s.end())+L" | retrying");}}catch(...){if(!stop)status(L"BLE error | retrying");}
 p->alive=false;{std::lock_guard<std::mutex> g(p->mutex);}if(subscribed){try{c.ValueChanged(token);}catch(...){}}if(service){try{service.Close();}catch(...){}}if(dev){try{dev.Close();}catch(...){}}if(!stop)waitStop(5000);
 }status(L"Disconnected");}
static void launch(bool connect,Device d={}){if(busy)return;stop=false;busy=true;monitoring=connect;EnableWindow(scanButton,FALSE);EnableWindow(combo,FALSE);EnableWindow(connectButton,connect);SetWindowTextW(connectButton,connect?L"Disconnect":L"Connect");job=std::thread([connect,d]{try{init_apartment(apartment_type::multi_threaded);try{if(connect)monitor(d);else scan();}catch(hresult_error const&e){status(e.message().c_str());}catch(...){status(L"Bluetooth operation failed");}uninit_apartment();}catch(...){status(L"WinRT initialization failed");}PostMessageW(window,DONE,0,0);});}
static void refresh(){Reading r;bool live;std::wstring s;{std::lock_guard<std::mutex> g(shared.mutex);r=shared.r;s=shared.status;live=shared.valid&&Clock::now()-shared.last<5s;if(shared.valid&&!live)s=L"Waiting for fresh readings...";}SetWindowTextW(statusLabel,s.c_str());if(!live){for(int i=0;i<8;i++)SetWindowTextW(labels[i],i%2?L"No live reading":L"--");SetWindowTextW(footer,L"Read-only | no current data");return;}wchar_t t[180];auto state=std::abs(r.a)<.5?L"Idle":r.a>0?L"Charging":L"Discharging";
 swprintf_s(t,L"%d %%",r.soc);SetWindowTextW(labels[0],t);swprintf_s(t,L"%.1f / %.1f Ah | %s",r.remaining,r.capacity,state);SetWindowTextW(labels[1],t);swprintf_s(t,L"%.2f V",r.v);SetWindowTextW(labels[2],t);swprintf_s(t,L"Average cell %.3f V",r.avg);SetWindowTextW(labels[3],t);swprintf_s(t,L"%.1f A  |  %.0f W",r.a,r.a*r.v);SetWindowTextW(labels[4],t);if(r.limit>0)swprintf_s(t,L"%s | %.0f%% of %.0f A limit",state,std::abs(r.a)/r.limit*100,r.limit);else swprintf_s(t,L"%s | Current limit unavailable",state);SetWindowTextW(labels[5],t);swprintf_s(t,L"\u0394 %d mV",r.delta);SetWindowTextW(labels[6],t);swprintf_s(t,L"%d active cells",r.cells);SetWindowTextW(labels[7],t);SetWindowTextW(footer,L"LIVE | Read-only | 1 second refresh");}
static HWND ctl(const wchar_t* cls,const wchar_t* text,DWORD style,int x,int y,int w,int h,int id,HFONT f){auto c=CreateWindowExW(0,cls,text,WS_CHILD|WS_VISIBLE|style,x,y,w,h,window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);SendMessageW(c,WM_SETFONT,reinterpret_cast<WPARAM>(f),TRUE);return c;}
static LRESULT CALLBACK proc(HWND h,UINT m,WPARAM w,LPARAM l){switch(m){case WM_COMMAND:switch(LOWORD(w)){case 1:launch(false);break;case 2:if(busy&&monitoring){stop=true;status(L"Disconnecting...");EnableWindow(connectButton,FALSE);}else if(!busy){int i=static_cast<int>(SendMessageW(combo,CB_GETCURSEL,0,0));Device d;{std::lock_guard<std::mutex> g(shared.mutex);if(i<0||i>=static_cast<int>(shared.devices.size()))break;d=shared.devices[i];}launch(true,d);}break;case 3:pinned=!pinned;SetWindowPos(h,pinned?HWND_TOPMOST:HWND_NOTOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE);SetWindowTextW(pinButton,pinned?L"Unpin":L"Pin");break;}return 0;case DONE:if(job.joinable())job.join();if(!monitoring){SendMessageW(combo,CB_RESETCONTENT,0,0);std::lock_guard<std::mutex> g(shared.mutex);for(auto &d:shared.devices){auto text=(d.likely?L"* ":L"")+(d.name.empty()?L"Unnamed BLE":d.name)+L" | "+addressText(d.address);SendMessageW(combo,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(text.c_str()));}if(!shared.devices.empty())SendMessageW(combo,CB_SETCURSEL,0,0);}busy=false;monitoring=false;EnableWindow(scanButton,TRUE);EnableWindow(combo,TRUE);EnableWindow(connectButton,SendMessageW(combo,CB_GETCOUNT,0,0)>0);SetWindowTextW(connectButton,L"Connect");refresh();return 0;case WM_TIMER:refresh();return 0;case WM_CTLCOLORSTATIC:SetTextColor(reinterpret_cast<HDC>(w),RGB(243,244,246));SetBkColor(reinterpret_cast<HDC>(w),RGB(17,24,39));return reinterpret_cast<LRESULT>(brush);case WM_CLOSE:stop=true;DestroyWindow(h);return 0;case WM_DESTROY:PostQuitMessage(0);return 0;}return DefWindowProcW(h,m,w,l);}
int WINAPI wWinMain(HINSTANCE inst,HINSTANCE,PWSTR,int){brush=CreateSolidBrush(RGB(17,24,39));font=CreateFontW(-15,0,0,0,400,0,0,0,DEFAULT_CHARSET,0,0,0,0,L"Segoe UI");large=CreateFontW(-28,0,0,0,650,0,0,0,DEFAULT_CHARSET,0,0,0,0,L"Segoe UI");WNDCLASSW wc{};wc.lpfnWndProc=proc;wc.hInstance=inst;wc.hCursor=LoadCursor(nullptr,IDC_ARROW);wc.hbrBackground=brush;wc.lpszClassName=L"JKBMSWinRT";RegisterClassW(&wc);window=CreateWindowExW(WS_EX_TOPMOST,wc.lpszClassName,L"JK BMS | Live battery",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,GetSystemMetrics(SM_CXSCREEN)-420,60,400,475,nullptr,nullptr,inst,nullptr);if(!window)return 1;combo=ctl(L"COMBOBOX",L"",CBS_DROPDOWNLIST|WS_VSCROLL,12,12,235,220,0,font);scanButton=ctl(L"BUTTON",L"Scan",0,253,12,52,26,1,font);pinButton=ctl(L"BUTTON",L"Unpin",0,311,12,62,26,3,font);connectButton=ctl(L"BUTTON",L"Connect",0,12,44,108,26,2,font);statusLabel=ctl(L"STATIC",L"Ready",0,12,77,365,34,0,font);const wchar_t* names[]={L"STATE OF CHARGE",L"PACK VOLTAGE",L"CURRENT / POWER",L"CELLS"};for(int i=0;i<4;i++){int y=112+i*74;ctl(L"STATIC",names[i],0,12,y,355,18,0,font);labels[2*i]=ctl(L"STATIC",L"--",0,12,y+18,355,33,0,large);labels[2*i+1]=ctl(L"STATIC",L"No live reading",0,12,y+51,355,20,0,font);}footer=ctl(L"STATIC",L"Read-only",0,12,415,355,20,0,font);ShowWindow(window,SW_SHOW);SetTimer(window,1,1000,nullptr);launch(false);MSG msg;while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}stop=true;if(job.joinable())job.detach(); // process is exiting; avoid waiting on a Windows BLE operation
 ExitProcess(0);}
