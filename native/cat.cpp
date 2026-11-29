#ifndef UNICODE
#define UNICODE
#endif
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <objidl.h>
#include <propidl.h>
#include <gdiplus.h>
#include <array>
#include <fstream>
#include <filesystem>
#include <regex>
#include <memory>
#include <string>
#include <random>
#include <stdexcept>
#include "motion.h"
using namespace Gdiplus;
constexpr wchar_t ClassName[]=L"NekoCatNative";
constexpr wchar_t RegistryPath[]=L"Software\\NekoBlack2Native";
constexpr UINT TrayMessage=WM_APP+1, OpenMessage=WM_APP+2, ClickMessage=WM_APP+3;
constexpr UINT TickTimer=1;
std::wstring skinFolder;
struct Settings {
    int speed=170,size=64,trans=40,dist=55,response=6,frame=160,sleepsec=12;
    int follow=1,sleep=1,ontop=1,visible=1;
} s;
struct Field { const wchar_t* name; const wchar_t* label; int Settings::* member; int min,max; };
const Field fields[]={
    {L"speed",L"Скорость (пикселей/сек)",&Settings::speed,20,600},
    {L"size",L"Размер (пиксели)",&Settings::size,32,256},
    {L"transparency",L"Прозрачность (%)",&Settings::trans,0,90},
    {L"distance",L"Дистанция до курсора (пикс.)",&Settings::dist,10,250},
    {L"response",L"Резкость реакции (1–20)",&Settings::response,1,20},
    {L"frame",L"Длительность кадра бега (мс)",&Settings::frame,60,1000},
    {L"sleepseconds",L"Засыпает через (секунд)",&Settings::sleepsec,2,120},
    {L"follow",L"Следовать за курсором",&Settings::follow,0,1},
    {L"sleep",L"Засыпать при бездействии",&Settings::sleep,0,1},
    {L"ontop",L"Поверх окон",&Settings::ontop,0,1},
    {L"visible",L"Показывать кота",&Settings::visible,0,1}
};
void loadSettings() {
    HKEY key;
    if(RegOpenKeyExW(HKEY_CURRENT_USER,RegistryPath,0,KEY_READ,&key)!=ERROR_SUCCESS)return;
    wchar_t path[1024]{}; DWORD bytes=sizeof(path);
    if(RegGetValueW(key,nullptr,L"skinFolder",RRF_RT_REG_SZ,nullptr,path,&bytes)==ERROR_SUCCESS)skinFolder=path;
    for(auto& f:fields){DWORD v=0,type=0,n=sizeof(v);
        if(RegQueryValueExW(key,f.name,nullptr,&type,(BYTE*)&v,&n)==ERROR_SUCCESS && type==REG_DWORD && n==sizeof(v))
            s.*(f.member)=std::clamp(int(v),f.min,f.max);
    }
    RegCloseKey(key);
}
bool saveSettings() {
    HKEY key;
    if(RegCreateKeyExW(HKEY_CURRENT_USER,RegistryPath,0,nullptr,0,KEY_WRITE,nullptr,&key,nullptr)!=ERROR_SUCCESS)return false;
    bool ok=true;
    for(auto& f:fields){DWORD v=s.*(f.member);ok &= RegSetValueExW(key,f.name,0,REG_DWORD,(BYTE*)&v,sizeof(v))==ERROR_SUCCESS;}
    ok &= RegSetValueExW(key,L"skinFolder",0,REG_SZ,(const BYTE*)skinFolder.c_str(),DWORD((skinFolder.size()+1)*sizeof(wchar_t)))==ERROR_SUCCESS;
    RegCloseKey(key);return ok;
}
std::wstring startupPath(){
    PWSTR folder=nullptr;
    if(FAILED(SHGetKnownFolderPath(FOLDERID_Startup,0,nullptr,&folder)))return {};
    std::wstring result=std::wstring(folder)+L"\\Кот Black2.lnk";CoTaskMemFree(folder);return result;
}
bool startupEnabled(){auto p=startupPath();return !p.empty() && GetFileAttributesW(p.c_str())!=INVALID_FILE_ATTRIBUTES;}
bool setStartup(bool enabled){
    auto p=startupPath();if(p.empty())return false;
    if(!enabled)return DeleteFileW(p.c_str()) || GetLastError()==ERROR_FILE_NOT_FOUND;
    IShellLinkW* link=nullptr;
    if(FAILED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&link))))return false;
    wchar_t exe[32768];DWORD n=GetModuleFileNameW(nullptr,exe,32768);
    HRESULT hr=n && n<32768?link->SetPath(exe):E_FAIL;
    if(SUCCEEDED(hr))hr=link->SetArguments(L"--autostart");
    if(SUCCEEDED(hr))hr=link->SetIconLocation(exe,0);
    IPersistFile* persist=nullptr;
    if(SUCCEEDED(hr))hr=link->QueryInterface(IID_PPV_ARGS(&persist));
    if(SUCCEEDED(hr)){hr=persist->Save(p.c_str(),TRUE);persist->Release();}
    link->Release();return SUCCEEDED(hr);
}
// A frame owns a persistent premultiplied-alpha surface; no GDI objects are created per tick.
struct Surface {
    HDC dc=nullptr;HBITMAP bitmap=nullptr;HGDIOBJ previous=nullptr;
    ~Surface(){if(dc){SelectObject(dc,previous);DeleteDC(dc);}if(bitmap)DeleteObject(bitmap);}
};
class Renderer {
    std::array<std::unique_ptr<Bitmap>,19> originals;
    std::array<std::unique_ptr<Surface>,19> cache;
    int cachedSize=0,lastPose=-1,lastAlpha=-1,lastX=INT_MIN,lastY=INT_MIN;
public:
    void load(HINSTANCE instance){
        for(int i=0;i<19;i++){
            HRSRC r=FindResourceW(instance,MAKEINTRESOURCEW(100+i),RT_RCDATA);
            if(!r)throw std::runtime_error("Missing frame");
            DWORD n=SizeofResource(instance,r);
            HGLOBAL mem=GlobalAlloc(GMEM_MOVEABLE,n);
            if(!mem)throw std::bad_alloc();
            void* data=GlobalLock(mem);
            if(!data){GlobalFree(mem);throw std::bad_alloc();}
            CopyMemory(data,LockResource(LoadResource(instance,r)),n);GlobalUnlock(mem);
            IStream* stream=nullptr;
            if(FAILED(CreateStreamOnHGlobal(mem,TRUE,&stream))){GlobalFree(mem);throw std::runtime_error("Image stream");}
            {Bitmap source(stream);
                if(source.GetLastStatus()!=Ok){stream->Release();throw std::runtime_error("Invalid PNG");}
                originals[i]=std::make_unique<Bitmap>(source.GetWidth(),source.GetHeight(),PixelFormat32bppPARGB);
                Graphics g(originals[i].get());g.SetCompositingMode(CompositingModeSourceCopy);g.DrawImage(&source,0,0);
            }
            stream->Release();
        }
    }
    void loadFolder(const std::wstring& folder){
        using namespace std::filesystem;
        auto base=path(folder);
        std::array<path,19> mapped;
        auto xml=base/L"skin.xml";
        if(exists(xml) && file_size(xml)<=262144){
            std::ifstream input(xml,std::ios::binary);
            std::string data((std::istreambuf_iterator<char>(input)),{});
            const std::regex motion(R"(<motion\s+([^>]*?)(?:/>|>([\s\S]*?)</motion\s*>))");
            const std::regex state(R"rx(\bstate\s*=\s*["']([^"']+)["'])rx");
            const std::regex item(R"rx(<item\s+[^>]*\bdrawable\s*=\s*["']([^"']+)["'])rx");
            const char* states[]={"stop","wait","wait","moveRight","moveRight","moveDownRight","moveDownRight","moveDown","moveDown","moveDownLeft","moveDownLeft","moveLeft","moveLeft","moveUpLeft","moveUpLeft","moveUp","moveUp","moveUpRight","moveUpRight"};
            for(auto it=std::sregex_iterator(data.begin(),data.end(),motion);it!=std::sregex_iterator();++it){
                std::smatch match;std::string attrs=(*it)[1],body=(*it)[2];
                if(!std::regex_search(attrs,match,state))continue;
                std::string name=match[1];std::array<path,2> files;
                int count=0;
                for(auto f=std::sregex_iterator(body.begin(),body.end(),item); f!=std::sregex_iterator() && count<2;++f){
                    auto drawable=(*f)[1].str();
                    if(drawable.find_first_of("/\\:")!=std::string::npos || drawable=="." || drawable=="..")continue;
                    auto file=base/u8path(drawable);
                    if(!file.has_extension())file+=L".png";
                    files[count++]=file;
                }
                if(count)for(int i=0;i<19;i++)if(name==states[i])mapped[i]=files[i && count>1?(i-1)%2:0];
            }
        }
        const wchar_t* frames[]={L"awake",L"sleep1",L"sleep2",L"right1",L"right2",L"downright1",L"downright2",L"down1",L"down2",L"downleft1",L"downleft2",L"left1",L"left2",L"upleft1",L"upleft2",L"up1",L"up2",L"upright1",L"upright2"};
        for(int i=0;i<19;i++){
            auto file=folder+L"\\"+frames[i]+L".png";
            if(!exists(path(file)) && !mapped[i].empty())file=mapped[i].wstring();
            Bitmap source(file.c_str());
            if(source.GetLastStatus()!=Ok || !source.GetWidth() || !source.GetHeight() ||
                source.GetWidth()>2048 || source.GetHeight()>2048)throw std::runtime_error("Invalid skin frame");
            int width=source.GetWidth(),height=source.GetHeight();
            int side=std::min(256,std::max(width,height));
            int fitWidth=std::max(1,MulDiv(width,side,std::max(width,height)));
            int fitHeight=std::max(1,MulDiv(height,side,std::max(width,height)));
            originals[i]=std::make_unique<Bitmap>(side,side,PixelFormat32bppPARGB);
            Graphics g(originals[i].get());
            g.Clear(Color(0,0,0,0));
            g.SetCompositingMode(CompositingModeSourceCopy);
            g.SetInterpolationMode(side<std::max(width,height)?InterpolationModeHighQualityBicubic:InterpolationModeNearestNeighbor);
            if(g.DrawImage(&source,Rect((side-fitWidth)/2,(side-fitHeight)/2,fitWidth,fitHeight),
                           0,0,width,height,UnitPixel)!=Ok)throw std::runtime_error("Unreadable skin frame");
        }
    }
    void invalidate(){lastPose=-1;}
    void resize(int size){
        if(cachedSize==size)return;
        std::array<std::unique_ptr<Surface>,19> next;
        for(int i=0;i<19;i++){
            auto frame=std::make_unique<Surface>();frame->dc=CreateCompatibleDC(nullptr);
            BITMAPINFO bi{};bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);bi.bmiHeader.biWidth=size;
            bi.bmiHeader.biHeight=-size;bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;
            void* bits=nullptr;frame->bitmap=CreateDIBSection(frame->dc,&bi,DIB_RGB_COLORS,&bits,nullptr,0);
            if(!frame->dc || !frame->bitmap)throw std::bad_alloc();
            frame->previous=SelectObject(frame->dc,frame->bitmap);
            ZeroMemory(bits,size*size*4);
            Graphics g(frame->dc);g.SetInterpolationMode(InterpolationModeNearestNeighbor);g.SetPixelOffsetMode(PixelOffsetModeHalf);
            g.DrawImage(originals[i].get(),0,0,size,size);next[i]=std::move(frame);
        }
        cache=std::move(next);cachedSize=size;invalidate();
    }
    void present(HWND window,int pose,double x,double y,int transparency){
        POINT p={LONG(std::round(x)),LONG(std::round(y))};int alpha=(100-transparency)*255/100;
        if(pose!=lastPose || alpha!=lastAlpha){
            SIZE size={cachedSize,cachedSize};POINT origin={0,0};BLENDFUNCTION blend={AC_SRC_OVER,0,BYTE(alpha),AC_SRC_ALPHA};
            if(!UpdateLayeredWindow(window,nullptr,&p,&size,cache[pose]->dc,&origin,0,&blend,ULW_ALPHA))return;
            lastPose=pose;lastAlpha=alpha;
        }else if(p.x!=lastX || p.y!=lastY){
            if(!SetWindowPos(window,nullptr,p.x,p.y,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE))return;
        }
        lastX=p.x;lastY=p.y;
    }
};
HINSTANCE instance;HWND cat=nullptr,settings=nullptr;HHOOK mouseHook=nullptr;
Motion motion;std::unique_ptr<Renderer> renderer;NOTIFYICONDATAW tray{};
UINT taskbarCreated=0;ULONGLONG lastTick=0,lastMaintenance=0;int interval=0;bool suspended=false;
std::mt19937 randomEngine{std::random_device{}()};
void openSettings();void apply();
void schedule(int milliseconds){if(interval!=milliseconds){SetTimer(cat,TickTimer,milliseconds,nullptr);interval=milliseconds;}}
LRESULT CALLBACK mouseProc(int code,WPARAM message,LPARAM data){
    if(code==HC_ACTION && message==WM_LBUTTONDOWN){auto p=((MSLLHOOKSTRUCT*)data)->pt;PostMessageW(cat,ClickMessage,0,MAKELPARAM(p.x,p.y));}
    return CallNextHookEx(mouseHook,code,message,data);
}
void updateHook(){
    bool wanted=!s.follow && s.visible && !suspended;
    if(!wanted && mouseHook){UnhookWindowsHookEx(mouseHook);mouseHook=nullptr;}
    if(wanted && !mouseHook)mouseHook=SetWindowsHookExW(WH_MOUSE_LL,mouseProc,instance,0);
}
void refreshTray(){Shell_NotifyIconW(NIM_ADD,&tray);}
void keepOnScreen(){
    RECT r={LONG(motion.x),LONG(motion.y),LONG(motion.x)+s.size,LONG(motion.y)+s.size};
    HMONITOR monitor=MonitorFromRect(&r,MONITOR_DEFAULTTONEAREST);MONITORINFO info{};info.cbSize=sizeof(info);
    if(GetMonitorInfoW(monitor,&info)){
        motion.x=std::clamp(motion.x,double(info.rcWork.left),double(std::max(info.rcWork.left,info.rcWork.right-s.size)));
        motion.y=std::clamp(motion.y,double(info.rcWork.top),double(std::max(info.rcWork.top,info.rcWork.bottom-s.size)));
    }
}
void showOverlay(){
    // The first ShowWindow call can inherit the launcher's show state.
    // The tray-only launch still needs a visible overlay without taking focus.
    UINT flags=SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOOWNERZORDER;
    SetWindowPos(cat,s.ontop?HWND_TOPMOST:HWND_NOTOPMOST,0,0,0,0,flags|SWP_SHOWWINDOW);
}
void apply(){
    RECT before{};GetWindowRect(cat,&before);
    int oldSize=before.right-before.left;
    if(oldSize>0 && oldSize!=s.size){motion.x+=(oldSize-s.size)/2.0;motion.y+=(oldSize-s.size)/2.0;}
    renderer->resize(s.size);keepOnScreen();
    if(s.follow)motion.randomTarget=false;
    renderer->invalidate();
    if(s.visible){
        renderer->present(cat,motion.pose,motion.x,motion.y,s.trans);
        showOverlay();
    }else{
        SetWindowPos(cat,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_HIDEWINDOW);
    }
    updateHook();lastTick=GetTickCount64();schedule(s.visible?16:1000);
}
void tick(){
    ULONGLONG now=GetTickCount64();double elapsed=std::min((now-lastTick)/1000.0,0.25);lastTick=now;
    if(now-lastMaintenance>=1000){
        lastMaintenance=now;
        if(s.visible && !suspended &&
           (!IsWindowVisible(cat) || (s.ontop && !(GetWindowLongPtrW(cat,GWL_EXSTYLE)&WS_EX_TOPMOST))))
            showOverlay();
    }
    if(!s.visible || suspended){schedule(1000);return;}
    POINT cursor;GetCursorPos(&cursor);
    double tx=s.follow?cursor.x-s.size/2.0:motion.targetX;
    double ty=s.follow?cursor.y-s.size/2.0:motion.targetY;
    motion.update(elapsed,tx,ty,s.follow||motion.randomTarget,s.speed,s.follow?s.dist:2,s.response,s.frame,s.sleep,s.sleepsec);
    renderer->present(cat,motion.pose,motion.x,motion.y,s.trans);
    schedule(motion.chasing || std::hypot(motion.vx,motion.vy)>0.5?16:100);
}
void chooseDestination(POINT click){
    if(s.follow || !s.visible)return;
    MONITORINFO info{};info.cbSize=sizeof(info);
    if(!GetMonitorInfoW(MonitorFromPoint(click,MONITOR_DEFAULTTONEAREST),&info))return;
    auto& r=info.rcWork;
    std::uniform_int_distribution<int> rx(r.left,std::max(r.left,r.right-s.size));
    std::uniform_int_distribution<int> ry(r.top,std::max(r.top,r.bottom-s.size));
    for(int attempt=0;attempt<12;attempt++){
        motion.targetX=rx(randomEngine);motion.targetY=ry(randomEngine);
        if(std::hypot(motion.targetX-motion.x,motion.targetY-motion.y)>s.size)break;
    }
    motion.randomTarget=true;motion.idle=0;lastTick=GetTickCount64();schedule(16);
}
HFONT uiFont=nullptr;int uiDpi=96;
int dip(int value){return MulDiv(value,uiDpi,96);}
void populateSettings(HWND w){
    for(int i=0;i<11;i++){
        auto& f=fields[i];int value=s.*(f.member);
        if(i<7)SetDlgItemInt(w,1000+i,value,FALSE);
        else CheckDlgButton(w,1000+i,value?BST_CHECKED:BST_UNCHECKED);
    }
    CheckDlgButton(w,1011,startupEnabled()?BST_CHECKED:BST_UNCHECKED);
    SetDlgItemTextW(w,1202,skinFolder.empty()?L"Black2 (встроенный)":skinFolder.c_str());
}
LRESULT CALLBACK SettingsProc(HWND w,UINT msg,WPARAM wp,LPARAM lp){
    switch(msg){
    case WM_CREATE:{
        uiDpi=GetDpiForWindow(w);
        uiFont=CreateFontW(-MulDiv(9,uiDpi,72),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
        for(int i=0;i<11;i++){
            auto& f=fields[i];
            if(i<7){
                CreateWindowW(L"STATIC",f.label,WS_CHILD|WS_VISIBLE,dip(15),dip(18+i*35),dip(255),dip(24),w,nullptr,instance,nullptr);
                CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",L"",WS_CHILD|WS_VISIBLE|ES_NUMBER|WS_TABSTOP,dip(280),dip(15+i*35),dip(95),dip(25),w,(HMENU)(INT_PTR)(1000+i),instance,nullptr);
            }else CreateWindowW(L"BUTTON",f.label,WS_CHILD|WS_VISIBLE|BS_AUTOCHECKBOX|WS_TABSTOP,dip(15),dip(270+(i-7)*28),dip(365),dip(23),w,(HMENU)(INT_PTR)(1000+i),instance,nullptr);
        }
        CreateWindowW(L"BUTTON",L"Запускать вместе с Windows",WS_CHILD|WS_VISIBLE|BS_AUTOCHECKBOX|WS_TABSTOP,dip(15),dip(382),dip(365),dip(23),w,(HMENU)1011,instance,nullptr);
        CreateWindowW(L"BUTTON",L"Применить",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_DEFPUSHBUTTON,dip(15),dip(484),dip(120),dip(30),w,(HMENU)1100,instance,nullptr);
        CreateWindowW(L"BUTTON",L"Закрыть",WS_CHILD|WS_VISIBLE|WS_TABSTOP,dip(145),dip(484),dip(100),dip(30),w,(HMENU)1101,instance,nullptr);
        CreateWindowW(L"STATIC",L"Без следования: щелчок ЛКМ отправляет кота в случайную точку. Клики проходят сквозь кота.",WS_CHILD|WS_VISIBLE,dip(15),dip(525),dip(370),dip(50),w,nullptr,instance,nullptr);
        CreateWindowW(L"BUTTON",L"Папка скина…",WS_CHILD|WS_VISIBLE|WS_TABSTOP,dip(15),dip(414),dip(136),dip(26),w,(HMENU)1200,instance,nullptr);
        CreateWindowW(L"BUTTON",L"Вернуть Black2",WS_CHILD|WS_VISIBLE|WS_TABSTOP,dip(161),dip(414),dip(136),dip(26),w,(HMENU)1201,instance,nullptr);
        CreateWindowW(L"STATIC",L"",WS_CHILD|WS_VISIBLE|SS_PATHELLIPSIS,dip(15),dip(450),dip(375),dip(25),w,(HMENU)1202,instance,nullptr);
        for(HWND h=GetWindow(w,GW_CHILD);h;h=GetWindow(h,GW_HWNDNEXT))SendMessageW(h,WM_SETFONT,(WPARAM)uiFont,TRUE);
        populateSettings(w);return 0;
    }
    case WM_COMMAND:
        if(LOWORD(wp)==1200 || LOWORD(wp)==1201){
            std::wstring folder;
            if(LOWORD(wp)==1200){
                BROWSEINFOW info{};
                info.hwndOwner=w;
                info.lpszTitle=L"Папка с PNG-кадрами старого скина Aneko";
                info.ulFlags=BIF_RETURNONLYFSDIRS|BIF_NEWDIALOGSTYLE;
                auto selected=SHBrowseForFolderW(&info);
                if(!selected)return 0;
                wchar_t path[MAX_PATH]{};
                bool ok=SHGetPathFromIDListW(selected,path);
                CoTaskMemFree(selected);
                if(!ok)return 0;
                folder=path;
            }
            try{
                auto candidate=std::make_unique<Renderer>();
                if(folder.empty())candidate->load(instance);
                else candidate->loadFolder(folder);
                candidate->resize(s.size);
                renderer=std::move(candidate);
                skinFolder=folder;
                apply();
                SetDlgItemTextW(w,1202,folder.empty()?L"Black2 (встроенный)":folder.c_str());
                if(!saveSettings())MessageBoxW(w,L"Не удалось сохранить выбор скина.",L"Neko Desktop",MB_ICONWARNING);
            }catch(...){
                MessageBoxW(w,L"Нужна папка с полным набором PNG для ожидания, сна и восьми направлений бега.",L"Neko Desktop",MB_ICONWARNING);
            }
            return 0;
        }
        if(LOWORD(wp)==1100){
            Settings next=s;
            for(int i=0;i<11;i++){
                auto& f=fields[i];BOOL ok=TRUE;
                int value=i<7?int(GetDlgItemInt(w,1000+i,&ok,FALSE)):int(IsDlgButtonChecked(w,1000+i)==BST_CHECKED);
                if(!ok || value<f.min || value>f.max){
                    std::wstring text=std::wstring(f.label)+L": допустимо от "+std::to_wstring(f.min)+L" до "+std::to_wstring(f.max)+L".";
                    MessageBoxW(w,text.c_str(),L"Проверь значение",MB_ICONWARNING);SetFocus(GetDlgItem(w,1000+i));return 0;
                }
                next.*(f.member)=value;
            }
            try{renderer->resize(next.size);}catch(...){MessageBoxW(w,L"Не удалось подготовить кадры этого размера.",L"Кот Black2",MB_ICONERROR);return 0;}
            bool autorun=IsDlgButtonChecked(w,1011)==BST_CHECKED;
            if(autorun!=startupEnabled() && !setStartup(autorun)){
                renderer->resize(s.size);
                MessageBoxW(w,L"Не удалось изменить автозапуск.",L"Кот Black2",MB_ICONERROR);return 0;
            }
            bool changedFollow=s.follow!=next.follow;s=next;
            if(changedFollow)motion.randomTarget=false;
            apply();
            if(!saveSettings())MessageBoxW(w,L"Не удалось сохранить настройки.",L"Кот Black2",MB_ICONERROR);
            if(!s.follow && s.visible && !mouseHook)MessageBoxW(w,L"Не удалось включить реакцию на щелчки. Попробуй перезапустить кота.",L"Кот Black2",MB_ICONWARNING);
            return 0;
        }
        if(LOWORD(wp)==1101){DestroyWindow(w);return 0;}break;
    case WM_DPICHANGED:{
        // Rebuild controls at the new monitor scale, retaining the applied settings.
        RECT desired=*(RECT*)lp;
        DestroyWindow(w);openSettings();SetWindowPos(settings,nullptr,desired.left,desired.top,0,0,SWP_NOSIZE|SWP_NOZORDER);return 0;
    }
    case WM_CLOSE:DestroyWindow(w);return 0;
    case WM_DESTROY:settings=nullptr;if(uiFont){DeleteObject(uiFont);uiFont=nullptr;}return 0;
    }
    return DefWindowProcW(w,msg,wp,lp);
}
void openSettings(){
    if(settings){populateSettings(settings);ShowWindow(settings,SW_RESTORE);SetForegroundWindow(settings);return;}
    POINT p;GetCursorPos(&p);
    // Initial size is corrected for the actual DPI after window creation.
    settings=CreateWindowExW(0,L"NekoSettingsNativeV2",L"Кот Black2 — настройки",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,p.x,p.y,430,620,nullptr,nullptr,instance,nullptr);
    RECT rect={0,0,dip(405),dip(576)};AdjustWindowRectExForDpi(&rect,GetWindowLongW(settings,GWL_STYLE),FALSE,0,uiDpi);
    MONITORINFO monitor{};monitor.cbSize=sizeof(monitor);
    GetMonitorInfoW(MonitorFromPoint(p,MONITOR_DEFAULTTONEAREST),&monitor);
    const int width=rect.right-rect.left,height=rect.bottom-rect.top;
    const auto& work=monitor.rcWork;
    SetWindowPos(settings,nullptr,work.left+std::max(0L,(work.right-work.left-width)/2),
                 work.top+std::max(0L,(work.bottom-work.top-height)/2),width,height,SWP_NOZORDER);
    ShowWindow(settings,SW_SHOWNORMAL);SetForegroundWindow(settings);
}
LRESULT CALLBACK CatProc(HWND w,UINT msg,WPARAM wp,LPARAM lp){
    if(taskbarCreated && msg==taskbarCreated){refreshTray();return 0;}
    switch(msg){
    case WM_TIMER:if(wp==TickTimer)tick();return 0;
    case ClickMessage:chooseDestination({LONG(short(LOWORD(lp))),LONG(short(HIWORD(lp)))});return 0;
    case OpenMessage:s.visible=1;apply();openSettings();return 0;
    case WM_DISPLAYCHANGE:motion.randomTarget=false;keepOnScreen();renderer->invalidate();apply();return 0;
    case WM_POWERBROADCAST:
        if(wp==PBT_APMSUSPEND){suspended=true;updateHook();}
        else if(wp==PBT_APMRESUMEAUTOMATIC){suspended=false;lastTick=GetTickCount64();keepOnScreen();updateHook();schedule(100);}
        return TRUE;
    case TrayMessage:
        if(LOWORD(lp)==WM_LBUTTONDBLCLK){openSettings();return 0;}
        if(LOWORD(lp)==WM_RBUTTONUP){
            HMENU menu=CreatePopupMenu();AppendMenuW(menu,MF_STRING,1,L"Настройки");
            AppendMenuW(menu,MF_STRING,2,s.visible?L"Скрыть кота":L"Показать кота");
            AppendMenuW(menu,MF_SEPARATOR,0,nullptr);AppendMenuW(menu,MF_STRING,3,L"Выход");
            POINT p;GetCursorPos(&p);SetForegroundWindow(w);
            int command=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,p.x,p.y,0,w,nullptr);DestroyMenu(menu);PostMessageW(w,WM_NULL,0,0);
            if(command==1)openSettings();
            if(command==2){s.visible=!s.visible;apply();saveSettings();}
            if(command==3)DestroyWindow(w);
            return 0;
        }break;
    case WM_DESTROY:
        KillTimer(w,TickTimer);if(mouseHook){UnhookWindowsHookEx(mouseHook);mouseHook=nullptr;}
        Shell_NotifyIconW(NIM_DELETE,&tray);if(settings)DestroyWindow(settings);PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(w,msg,wp,lp);
}
int WINAPI wWinMain(HINSTANCE h,HINSTANCE,LPWSTR command,int){
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HANDLE mutex=CreateMutexW(nullptr,FALSE,L"Local\\NekoBlack2.SingleInstance.V2");
    if(!mutex)return 1;
    if(GetLastError()==ERROR_ALREADY_EXISTS){
        for(int i=0;i<30;i++){
            if(HWND previous=FindWindowW(ClassName,nullptr)){
                if(wcscmp(command,L"--autostart")!=0)PostMessageW(previous,OpenMessage,0,0);
                break;
            }Sleep(50);
        }
        CloseHandle(mutex);return 0;
    }
    instance=h;CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);loadSettings();s.visible=1;
    ULONG_PTR token=0;GdiplusStartupInput input;
    if(GdiplusStartup(&token,&input,nullptr)!=Ok){CloseHandle(mutex);CoUninitialize();return 1;}
    int result=0;
    try{
        renderer=std::make_unique<Renderer>();if(!skinFolder.empty()){try{renderer->loadFolder(skinFolder);}catch(...){skinFolder.clear();}} if(skinFolder.empty())renderer->load(h);renderer->resize(s.size);
        WNDCLASSW wc{};wc.hInstance=h;wc.lpszClassName=ClassName;wc.lpfnWndProc=CatProc;
        wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hIcon=LoadIconW(h,MAKEINTRESOURCEW(1));
        if(!RegisterClassW(&wc))throw std::runtime_error("Window class");
        wc.lpszClassName=L"NekoSettingsNativeV2";wc.lpfnWndProc=SettingsProc;wc.hbrBackground=(HBRUSH)(COLOR_BTNFACE+1);RegisterClassW(&wc);
        POINT p;GetCursorPos(&p);motion.x=p.x-100;motion.y=p.y-100;
        cat=CreateWindowExW(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,ClassName,L"",WS_POPUP,int(motion.x),int(motion.y),s.size,s.size,nullptr,nullptr,h,nullptr);
        if(!cat)throw std::runtime_error("Window creation");
        tray.cbSize=sizeof(tray);tray.hWnd=cat;tray.uID=1;tray.uFlags=NIF_MESSAGE|NIF_ICON|NIF_TIP;
        tray.uCallbackMessage=TrayMessage;tray.hIcon=LoadIconW(h,MAKEINTRESOURCEW(1));wcscpy_s(tray.szTip,L"Кот Black2");
        taskbarCreated=RegisterWindowMessageW(L"TaskbarCreated");refreshTray();apply();
        if(wcscmp(command,L"--autostart")!=0)openSettings();
        MSG msg;int status;
        while((status=GetMessageW(&msg,nullptr,0,0))>0){
            if(!settings || !IsDialogMessageW(settings,&msg)){TranslateMessage(&msg);DispatchMessageW(&msg);}
        }
        if(status<0)result=1;
    }catch(...){MessageBoxW(nullptr,L"Не удалось запустить кота. Попробуй запустить приложение повторно.",L"Кот Black2",MB_ICONERROR);result=1;}
    if(cat && IsWindow(cat))DestroyWindow(cat);
    renderer.reset();GdiplusShutdown(token);CoUninitialize();CloseHandle(mutex);return result;
}





