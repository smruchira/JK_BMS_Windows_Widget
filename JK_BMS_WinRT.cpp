// Native Win32 / C++/WinRT, unpaired BLE JK02 monitor. Windows 10 1703+.
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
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
static HWND window,combo,scanButton,connectButton,pinButton,statusLabel;
static HFONT font,smallFont,medium,big,heading; static HBRUSH brush; static bool monitoring=false,pinned=true,busy=false;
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
// Compact native UI. BLE scanner, monitor, parser and requests above are unchanged.
static constexpr int W=244, H=184, EXTRA=110;
static int dpi=96;
static bool expanded=true, visibleLive=false;
static Reading visibleReading{};
static std::wstring visibleStatus=L"Ready";
static int px(int n){return MulDiv(n,dpi,96);}
static RECT rc(int x,int y,int w,int h){return RECT{px(x),px(y),px(x+w),px(y+h)};}
static const COLORREF bg=RGB(18,23,32), panel=RGB(28,35,46), ink=RGB(239,244,250), muted=RGB(155,170,186), green=RGB(75,222,154), amber=RGB(255,190,88), blue=RGB(114,180,255);
static HFONT makeFont(int size,int weight=400){return CreateFontW(-px(size),0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");}
static void fill(HDC dc,int x,int y,int w,int h,COLORREF c){RECT r=rc(x,y,w,h);SetDCBrushColor(dc,c);FillRect(dc,&r,(HBRUSH)GetStockObject(DC_BRUSH));}
static void roundFill(HDC dc,int x,int y,int w,int h,int rad,COLORREF c){auto b=SelectObject(dc,GetStockObject(DC_BRUSH));auto p=SelectObject(dc,GetStockObject(NULL_PEN));SetDCBrushColor(dc,c);RoundRect(dc,px(x),px(y),px(x+w),px(y+h),px(rad),px(rad));SelectObject(dc,p);SelectObject(dc,b);}
static void txt(HDC dc,const wchar_t* s,int x,int y,int w,int h,HFONT f,COLORREF c,UINT align=DT_LEFT){auto old=SelectObject(dc,f);SetTextColor(dc,c);SetBkMode(dc,TRANSPARENT);RECT r=rc(x,y,w,h);DrawTextW(dc,s,-1,&r,align|DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);SelectObject(dc,old);}
static void resizeWidget(){
 int height=px(H+(expanded?EXTRA:0));RECT r{};GetWindowRect(window,&r);MONITORINFO mi{sizeof(mi)};GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&mi);
 int x=std::max<int>(mi.rcWork.left,std::min<int>(r.left,mi.rcWork.right-px(W)));int y=std::max<int>(mi.rcWork.top,std::min<int>(r.top,mi.rcWork.bottom-height));
 SetWindowPos(window,nullptr,x,y,px(W),height,SWP_NOZORDER|SWP_NOACTIVATE);HRGN region=CreateRoundRectRgn(0,0,px(W)+1,height+1,px(20),px(20));if(!SetWindowRgn(window,region,TRUE))DeleteObject(region);
 for(HWND c:{combo,scanButton,connectButton,pinButton,statusLabel})ShowWindow(c,expanded?SW_SHOW:SW_HIDE);
 InvalidateRect(window,nullptr,FALSE);
}
static void setExpanded(bool on){expanded=on;resizeWidget();}
static void togglePin(){pinned=!pinned;SetWindowPos(window,pinned?HWND_TOPMOST:HWND_NOTOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);SetWindowTextW(pinButton,pinned?L"Unpin":L"Pin");InvalidateRect(window,nullptr,FALSE);}
static void refresh(){Reading r;bool live;std::wstring s;{std::lock_guard<std::mutex> g(shared.mutex);r=shared.r;s=shared.status;live=shared.valid&&Clock::now()-shared.last<5s;if(shared.valid&&!live)s=L"Waiting for fresh readings...";}
 visibleReading=r;visibleLive=live;if(s!=visibleStatus){visibleStatus=s;SetWindowTextW(statusLabel,s.c_str());}InvalidateRect(window,nullptr,FALSE);
}
static void draw(HDC dc){
 const Reading &r=visibleReading;const bool live=visibleLive;wchar_t t[128];int height=H+(expanded?EXTRA:0);
 fill(dc,0,0,W,height,bg);
 txt(dc,L"JK BMS",12,5,76,20,heading,ink);
 COLORREF dot=live?green:busy?amber:muted;roundFill(dc,91,12,7,7,7,dot);
 txt(dc,live?L"LIVE":busy?L"LINKING":L"OFFLINE",102,5,68,20,smallFont,dot);
 if(pinned)txt(dc,L"\u2022",171,5,13,20,heading,muted,DT_CENTER);
 txt(dc,L"\u22EF",185,2,26,25,medium,muted,DT_CENTER);
 txt(dc,L"\u00D7",213,2,24,25,medium,muted,DT_CENTER);
 // Primary SOC and thin battery progress bar.
 txt(dc,L"STATE OF CHARGE",12,27,150,14,smallFont,muted);
 if(live)swprintf_s(t,L"%d%%",r.soc);else wcscpy_s(t,L"--%");
 txt(dc,t,10,40,108,38,big,live?green:muted);
 const wchar_t* state=std::abs(r.a)<.5?L"Idle":r.a>0?L"Charging":L"Discharging";
 if(live){swprintf_s(t,L"%.1f / %.1f Ah",r.remaining,r.capacity);txt(dc,t,115,45,117,17,font,ink,DT_RIGHT);txt(dc,state,115,62,117,15,smallFont,std::abs(r.a)<.5?muted:r.a>0?green:blue,DT_RIGHT);}else{txt(dc,L"No live data",115,52,117,18,font,muted,DT_RIGHT);}
 roundFill(dc,12,80,220,5,5,panel);if(live&&r.soc>0)roundFill(dc,12,80,std::max(1,220*std::min(100,r.soc)/100),5,5,green);
 // Two compact metric cards, with secondary values below.
 roundFill(dc,10,93,110,53,9,panel);roundFill(dc,124,93,110,53,9,panel);
 txt(dc,L"PACK VOLTAGE",18,97,96,13,smallFont,muted);txt(dc,L"CURRENT",132,97,94,13,smallFont,muted);
 if(live)swprintf_s(t,L"%.2f V",r.v);else wcscpy_s(t,L"-- V");txt(dc,t,18,110,96,21,medium,ink);
 if(live)swprintf_s(t,L"Avg %.3f V",r.avg);else wcscpy_s(t,L"Avg -- V");txt(dc,t,18,131,96,13,smallFont,muted);
 if(live)swprintf_s(t,L"%+.1f A",r.a);else wcscpy_s(t,L"-- A");txt(dc,t,132,110,94,21,medium,ink);
 if(live)swprintf_s(t,L"%+.0f W",r.a*r.v);else wcscpy_s(t,L"-- W");txt(dc,t,132,131,94,13,smallFont,blue);
 if(live)swprintf_s(t,L"\u0394 %d mV  |  %d cells",r.delta,r.cells);else wcscpy_s(t,L"\u0394 -- mV  |  -- cells");
 txt(dc,t,12,149,220,17,font,live?ink:muted);
 if(live&&r.limit>0)swprintf_s(t,L"%.0f%% of %.0f A limit",std::abs(r.a)/r.limit*100,r.limit);else if(live)wcscpy_s(t,L"Current limit unavailable");else wcscpy_s(t,L"Open menu to connect");
 txt(dc,t,12,165,220,14,smallFont,muted);
 if(expanded){fill(dc,10,H,224,1,panel);txt(dc,L"BLUETOOTH DEVICE",12,H+4,220,15,smallFont,muted);}
}
static HWND ctl(const wchar_t* cls,const wchar_t* text,DWORD style,int x,int y,int w,int h,int id,HFONT f){auto c=CreateWindowExW(0,cls,text,WS_CHILD|WS_VISIBLE|style,px(x),px(y),px(w),px(h),window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);SendMessageW(c,WM_SETFONT,reinterpret_cast<WPARAM>(f),TRUE);return c;}
static void showMenu(HWND h,int x,int y){HMENU m=CreatePopupMenu();AppendMenuW(m,MF_STRING,10,expanded?L"Hide connection settings":L"Show connection settings");AppendMenuW(m,MF_STRING|(pinned?MF_CHECKED:MF_UNCHECKED),3,L"Always on top");AppendMenuW(m,MF_SEPARATOR,0,nullptr);AppendMenuW(m,MF_STRING,11,L"Exit widget");SetForegroundWindow(h);auto cmd=TrackPopupMenu(m,TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTBUTTON,x,y,0,h,nullptr);DestroyMenu(m);if(cmd)SendMessageW(h,WM_COMMAND,cmd,0);}
static LRESULT CALLBACK proc(HWND h,UINT m,WPARAM w,LPARAM l){switch(m){
 case WM_COMMAND:switch(LOWORD(w)){
 case 1:launch(false);refresh();break;
 case 2:if(busy&&monitoring){stop=true;status(L"Disconnecting...");EnableWindow(connectButton,FALSE);refresh();}else if(!busy){int i=static_cast<int>(SendMessageW(combo,CB_GETCURSEL,0,0));Device d;{std::lock_guard<std::mutex> g(shared.mutex);if(i<0||i>=static_cast<int>(shared.devices.size()))break;d=shared.devices[i];}launch(true,d);setExpanded(false);refresh();}break;
 case 3:togglePin();break;case 10:setExpanded(!expanded);break;case 11:SendMessageW(h,WM_CLOSE,0,0);break;}return 0;
 case DONE:if(job.joinable())job.join();if(!monitoring){SendMessageW(combo,CB_RESETCONTENT,0,0);std::lock_guard<std::mutex> g(shared.mutex);for(auto &d:shared.devices){auto text=(d.likely?L"* ":L"")+(d.name.empty()?L"Unnamed BLE":d.name)+L" | "+addressText(d.address);SendMessageW(combo,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(text.c_str()));}if(!shared.devices.empty())SendMessageW(combo,CB_SETCURSEL,0,0);}busy=false;monitoring=false;EnableWindow(scanButton,TRUE);EnableWindow(combo,TRUE);EnableWindow(connectButton,SendMessageW(combo,CB_GETCOUNT,0,0)>0);SetWindowTextW(connectButton,L"Connect");refresh();return 0;
 case WM_TIMER:refresh();return 0;
 case WM_PAINT:{PAINTSTRUCT ps{};HDC dc=BeginPaint(h,&ps);RECT r{};GetClientRect(h,&r);HDC mem=CreateCompatibleDC(dc);HBITMAP bm=CreateCompatibleBitmap(dc,r.right,r.bottom);if(mem&&bm){auto old=SelectObject(mem,bm);draw(mem);BitBlt(dc,0,0,r.right,r.bottom,mem,0,0,SRCCOPY);SelectObject(mem,old);}else draw(dc);if(bm)DeleteObject(bm);if(mem)DeleteDC(mem);EndPaint(h,&ps);return 0;}
 case WM_ERASEBKGND:return 1;
 case WM_LBUTTONDOWN:{int x=GET_X_LPARAM(l),y=GET_Y_LPARAM(l);if(y<px(27)&&x>=px(213)){SendMessageW(h,WM_CLOSE,0,0);}else if(y<px(27)&&x>=px(185)){setExpanded(!expanded);}else{ReleaseCapture();POINT pt{GET_X_LPARAM(l),GET_Y_LPARAM(l)};ClientToScreen(h,&pt);SendMessageW(h,WM_NCLBUTTONDOWN,HTCAPTION,MAKELPARAM(pt.x,pt.y));}return 0;}
 case WM_CONTEXTMENU:{int x=GET_X_LPARAM(l),y=GET_Y_LPARAM(l);if(x==-1&&y==-1){RECT r{};GetWindowRect(h,&r);x=r.left+px(185);y=r.top+px(27);}showMenu(h,x,y);return 0;}
 case WM_CTLCOLORSTATIC:SetTextColor(reinterpret_cast<HDC>(w),muted);SetBkColor(reinterpret_cast<HDC>(w),bg);return reinterpret_cast<LRESULT>(brush);
 case WM_CLOSE:stop=true;DestroyWindow(h);return 0;case WM_DESTROY:KillTimer(h,1);PostQuitMessage(0);return 0;
 }return DefWindowProcW(h,m,w,l);}
int WINAPI wWinMain(HINSTANCE inst,HINSTANCE,PWSTR,int){
 SetProcessDPIAware();HDC screen=GetDC(nullptr);if(screen){dpi=GetDeviceCaps(screen,LOGPIXELSX);ReleaseDC(nullptr,screen);}if(dpi<=0)dpi=96;
 brush=CreateSolidBrush(bg);font=makeFont(12);smallFont=makeFont(10);medium=makeFont(18,600);big=makeFont(35,650);heading=makeFont(13,650);
 WNDCLASSW wc{};wc.lpfnWndProc=proc;wc.hInstance=inst;wc.hCursor=LoadCursor(nullptr,IDC_ARROW);wc.hbrBackground=brush;wc.lpszClassName=L"JKBMSCompact";RegisterClassW(&wc);
 RECT work{};SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);window=CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW,wc.lpszClassName,L"JK BMS Desktop Widget",WS_POPUP|WS_CLIPCHILDREN,work.right-px(W+16),work.top+px(16),px(W),px(H+EXTRA),nullptr,nullptr,inst,nullptr);if(!window)return 1;
 combo=ctl(L"COMBOBOX",L"",CBS_DROPDOWNLIST|WS_VSCROLL,12,H+20,220,200,0,font);scanButton=ctl(L"BUTTON",L"Scan",0,12,H+48,63,23,1,font);connectButton=ctl(L"BUTTON",L"Connect",0,80,H+48,85,23,2,font);pinButton=ctl(L"BUTTON",L"Unpin",0,170,H+48,62,23,3,font);statusLabel=ctl(L"STATIC",L"Ready",SS_LEFT,12,H+75,220,32,0,smallFont);
 EnableWindow(connectButton,FALSE);resizeWidget();ShowWindow(window,SW_SHOW);SetTimer(window,1,1000,nullptr);launch(false);refresh();MSG msg;while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}stop=true;if(job.joinable())job.detach();ExitProcess(0);
}
