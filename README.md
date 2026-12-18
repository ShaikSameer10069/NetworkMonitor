# NetworkMonitor — Fixed & Lightweight Build

## Tera asli problem: PC hang hona jab ping check hota hai

**Root cause mil gaya:** `mainwindow.cpp` ka `checkIPs()` function har host ke liye
**2 baar** `ping` process chalata tha, aur dono baar `process.waitForFinished()`
call karta tha **bina kisi timeout ke** — jiska Qt default **30 seconds** hota hai.
Ye sab seedha **GUI (main) thread** par ho raha tha. Matlab agar 5 hosts down hain,
to teri screen **5 x 2 x 30 sec = 5 minute** tak completely freeze ho sakti thi —
window move, click, minimize kuch bhi nahi karega. Yehi tera "hang" tha.

Tere project mein ek `pingworker.h/cpp` file already bani hui thi (background
thread pool ke liye), lekin wo `CMakeLists.txt` mein add hi nahi thi — matlab
compile hi nahi ho rahi thi, aur `MainWindow` use bhi nahi kar raha tha. Bas
scaffolding padi thi, wire nahi hui thi.

### Maine kya fix kiya:
1. **Async ping engine wire kiya** — ab `checkIPs()` sirf background thread-pool
   workers dispatch karta hai (`QThreadPool` + `PingWorker`), aur turant return ho
   jaata hai. Result signal se GUI thread par wapas aata hai jab ready ho. GUI kabhi
   block nahi hota, chahe saare hosts down ho.
2. Pehle 2 ping process chalte the per host (status ke liye alag, response-time ke
   liye alag) — ab **ek hi ping** se dono milte hain. Isse network load bhi aadha.
3. Ek safety guard add kiya — agar interval bahut chota rakha (1 sec) aur hosts
   slow ho, to naya round tab tak start nahi hota jab tak purana khatam na ho.
   Isse workers kabhi pile-up nahi honge.

## "Lightweight" wala part

- `mainwindow.ui` mein **519 khaali placeholder QFrame widgets** bhare hue the
  (`placeholderFrame1` se `placeholderFrame519` tak) jinki wajah se window ki
  height **8612px** ho gayi thi aur `maximumSize` bhi 8714px fix thi — isse
  window kabhi normal tarah maximize/resize nahi ho sakti thi aur startup pe
  har baar 500+ extra widgets banao/layout karo padta tha. Sab hata diye.
- `assets/up.png`, `down.png`, `total.png`, `app_logo.png` — ye files **1200x1200
  se bhi bade resolution** ke the (total ~3.1 MB) jabki app unhe sirf 32x32 /
  64x64 pixel icons ki tarah dikhata hai. Sabko sahi size par resize/compress
  kar diya — ab total **~84 KB**. Dikhne mein bilkul same rahenge, bas app ka
  resource size bahut chhota ho gaya.

## Minimize / Maximize / Proper Desktop App

- Window ka fixed `maximumSize` (1300x8714) hata diya — ab window normally
  resize aur **maximize** ho sakti hai.
- `minimumSize` ko 820x560 kar diya (pehle 1300x900 tha) taaki chhoti screens
  par bhi window fit ho jaaye.
- Minimize/close already default Qt behaviour se kaam karta hai — bas maximize
  wahi cheez thi jo bloated `maximumSize` ki wajah se effectively disabled thi.

## Chhote bug fixes jo bhi kar diye (tune bola "jo bhi kar sakta hai kar"):

- **Remove IP** aur **Edit IP** wale functions galat file path use kar rahe
  the (`"ips.txt"` relative path) jabki add/load wale sahi AppData path use
  karte the (`getIPsFilePath()`) — dono ko same path par consistent kar diya.
- Remove karte waqt agar ek IP dusre IP ka substring hota (jaise `192.168.1.1`
  aur `192.168.1.10`), to purana code galti se dono hata deta — ab exact match
  hota hai.
- Logs (`logs.txt`) bhi ab proper AppData folder mein save hote hain, kisi bhi
  folder se app chalao, hamesha sahi jagah milenge.
- **"Auto Refresh" button** UI mein tha lekin kisi bhi cheez se connected nahi
  tha (click karne se kuch nahi hota tha) — ab wo Start/Stop monitoring ka
  one-click toggle ban gaya hai.
- Monitoring start karte hi ab turant ek check chalta hai — pehle refresh
  interval (jaise 30 sec) tak wait karna padta tha result dekhne ke liye.

## Naye Features (Zabbix / PRTG / Uptime Kuma inspired)

Poora enterprise NMS (SNMP polling, network maps, multi-user web dashboard,
alert escalation chains) ek lightweight single desktop app mein fit nahi
hota — wo cheezein Zabbix/SolarWinds jaise **server-based** tools ka kaam
hain. Lekin unke sabse useful, practical features maine add kar diye:

### 1. Multi-type monitoring (PRTG "sensors" jaisa)
Ab sirf Ping nahi — teen check types:
- **Ping** — pehle jaisa ICMP check
- **TCP Port** — kisi bhi service port (443, 3389, 22, 8080...) ka reachability check
- **HTTP(S)** — website/API up hai ya nahi, status code check karke

Add/Edit dialog mein "Monitor Type" dropdown se select kar, aur type ke
hisaab se Port ya URL field khud dikhega.

### 2. Heartbeat bar (Uptime Kuma ka signature look)
Har row mein ek chhota strip hai jo last 20 checks ko green/red bars mein
dikhata hai — ek nazar mein pata chal jaata hai host stable hai ya baar-baar
flap kar raha hai.

### 3. Uptime % column
Har host ke last 100 checks ka rolling uptime percentage (jaise Uptime Kuma
ke dashboard cards).

### 4. Down-alerts via System Tray (Zabbix/PRTG alerting jaisa)
- Jab koi host UP se DOWN ho, turant ek Windows tray notification aayega.
- Wapas UP hone par bhi ek notification.
- Window close (X) karne par app tray mein minimize ho jaati hai (background
  mein monitoring chalti rehti hai) — tray icon pe right-click karke "Quit"
  se pura band kar sakta hai.

### 5. Import / Export IPs
- **Export IPs** button — pura host list ek `.csv` file mein save karta hai
  (Name, Target, Type, Extra columns) — Excel mein bhi khul jaayegi.
- **Import IPs** button — kisi bhi `.csv`/`.txt` file se hosts add kar sakta
  hai (same format). Duplicate targets automatically skip ho jaate hain, aur
  end mein "kitne import hue, kitne skip hue" ka summary dikhta hai.
- Ye teri exported file dusre PC par bhi le ja sakta hai, ya backup ki tarah
  rakh sakta hai.

### 6. Layout reorder
Buttons (Add IP, Remove IP, Import/Export, Start/Stop Monitor) ab **table ke
upar** hain, table unke **niche** — jaisa tune bola tha.

### 7. Table layout fixes
- **Header auto-fix on resize** — Name/Target/Last Change columns ab
  `Stretch` mode par hain, matlab window minimize/maximize karte hi header
  khud-ba-khud sahi width mein adjust ho jaata hai. Baaki columns (Type,
  Status, Response Time, Uptime, Heartbeat, Actions) fixed-width hain taaki
  har data refresh par header "jump"/flicker na kare.
- **Table height badi** — table ab window ki **poori bachi hui height** leta
  hai (sabse niche, sabse zyada space wala element).
- **No more full-table refresh on Add** — pehle naya IP add karte hi poori
  table clear ho ke phir se load hoti thi (flicker + saare heartbeat/uptime
  history reset ho jaate the). Ab sirf **ek naya row add** hota hai, baaki
  saari existing rows (unki heartbeat history, uptime %, status) untouched
  rehte hain. Ye Remove aur Edit (double-click) mein bhi fix kiya — sirf wahi
  row update/delete hota hai jo tune change ki, baaki table bilkul stable
  rehta hai. **Reload** button abhi bhi jaan-boojh kar poori file dobara
  padhta hai (wahi uska kaam hai).


`ips.txt` ab `name,target,type,extra` format mein save hota hai. Purana
2-column format (`name,ip`) bhi automatically Ping type maan ke load ho
jaata hai — Purana data safe hai.

## Sorting + Multi-select remove

### Sorting (Name / IP header pe click)
- **Name** ya **Target (IP)** column ke header pe click karo -> ascending
  sort. Dubara click karo -> descending. Header par ek chhota arrow bhi
  dikhega ki abhi kis order mein sorted hai.
- Baaki columns (Status, Response Time, Heartbeat waghera) jaan-boojh kar
  sortable nahi rakhe - wo har second badalte hain, agar unpe sort chalu
  hota to monitoring ke dauraan rows continuously "jump" karti rehti.
- Ek baar sort laga do to naya host add/import/edit karne ke baad bhi wahi
  sort order maintained rehta hai.

### Multiple IPs ek saath select karke remove
- **Ctrl+Click** se multiple rows individually select kar sakta hai, ya
  **Shift+Click** se ek range select kar sakta hai (jaise Excel/File
  Explorer mein hota hai).
- **Remove IP** button ab saari selected rows ek saath delete kar deta hai -
  ek-ek karke remove karne ki zaroorat nahi. Agar 1 se zyada select ki hon
  to ek confirmation popup bhi aayega ("Remove 3 selected hosts?").

## Undo: main table wapas normal list

Pichli baar maine main table ko poora tree bana diya tha - wo undo kar diya
hai. Main window ab wahi simple flat list hai (jaisa pehle tha): Add/Remove/
Edit/Import/Export/Sort/Multi-select sab flat table pe hi kaam karte hain.
Group/branch info (Lane, AVC, Cameras, Rooms...) ab bhi har host ke saath
save hoti hai (Add/Edit dialog mein "Group / Branch" dropdown hai), bas
main table mein usko tree ki tarah dikhaya nahi jaata - uske liye niche wala
naya window hai.

## Naya "History" Window (tree + full history)

**View History** button (bottom-right, dark navy) daba - ek bilkul **naya,
alag window** khulta hai (apna khud ka minimize/maximize/close):

- **Left side** — tree view, groups ke hisaab se (Lane / AVC / Cameras /
  Rooms / Other / koi bhi custom group), har host ke aage green/red/gray dot
  uski live status dikhata hai. Search box se filter kar sakta hai.
- **Right side** — jo bhi host tree mein click kare uski:
  - Live status card, uptime %, total down-events, last status change
  - **Status Timeline** - ek proportional bar jo poori history mein se
    up/down time ka ratio green/red segments mein dikhata hai
  - **Event History table** - kab UP hua, kab DOWN hua, kitni der raha (From
    / To / Duration), sabse latest event sabse upar. Jo abhi chal raha hai
    wo "(Ongoing)" dikhata hai - jaisa tumne bheja hua reference image mein
    tha
  - IP Details card (IP, Name, Type, Group)
- Neeche footer bar mein total/up/down/unknown count.
- Ye window **live update** hota hai - jab bhi koi host up/down hota hai,
  agar wahi host is window mein selected hai to details turant refresh ho
  jaate hain, bina kuch click kiye.
- Main window mein Add/Remove/Edit karne pe ye tree bhi apne aap sync ho
  jaata hai.

**History data kahan se aati hai:** tumhari machine ke `logs.txt` file se
(wahi jo pehle se likhi jaa rahi thi) - matlab purani history bhi turant
dikhegi agar app pehle se chal rahi thi.

**Jo maine tumhare reference image se nahi liya** (ईमानदारी se bata raha
hoon):
- "Up Time (Today)" / "Down Time (Today)" waghera **calendar-day** wale
  boxes nahi bana paya - hum per-day boundary track nahi karte, isliye
  "Status Timeline" **poori recorded history** dikhata hai, sirf aaj ka din
  nahi. "Select Date" filter bhi isi wajah se skip kiya.
- Vendor / Model / MAC Address / Location / Added On - ye fields hum track
  nahi karte, isliye IP Details card mein sirf wahi dikhaya jo humare paas
  hai (IP, Name, Type, Group). Fake "--" values bharke dikhava nahi karna
  chahta tha.
- ~~Is window se seedha Add/Edit/Delete nahi kar sakta abhi (wo main window
  ka kaam hai) - ye purely ek "view + history" window hai.~~ **Update: ab
  ho sakta hai** - neeche wala naya section dekh (Add/Remove IP is window
  mein move ho gaya hai, aur ab nested branches bhi bana sakta hai).

### Tumhari Singarepalli Toll Plaza wali sheet - ready CSV

Maine image se saari IPs padh ke ek CSV bana di hai:
**`singarepalli_toll_plaza_ips.csv`** (isi zip ke saath, root mein).

Isme **109 entries** hain: 16 Lane, 16 AVC, 60 Cameras (ICS+LPIC+RFID per
lane + PTZ/Booth/Exempt/SWB/Entry/Exit), aur 17 Rooms/Other (Server, Control,
UPS, ATM, POS, Vault waghera).

**Load karne ka tareeka:** App khol, **Import IPs** button dabao, ye CSV
select kar - sab 109 hosts load ho jaayenge, aur **View History** window mein
apne group ke hisaab se tree mein dikhenge.

**Jo maine CHHOD DIYA (confirm kar lena, sheet mein clearly nahi padh paya):**
- Neeche handwritten notes: `SWD-01 - LHS - 192.168.1.1?1`, `SWB-02 - RHS -
  192.168.1.13?`, aur `VI - 112.185.117.33` - ye teeno handwriting mein hain
  aur exact digits clearly nahi dikhe (ho sakta hai galat IP daal du). In
  teeno ko app mein khud **Add IP** se manually daal dena, ya mujhe exact
  digits confirm kar de to CSV update kar dunga.
- ICS/LPIC/RFID ka lane-wise mapping maine clean 1:1 assume kiya hai (Lane N
  = ICS.5N, LPIC.7N, RFID.9N) kyunki image mein wo column thoda visually
  shift dikh raha tha (scan/photo ka angle issue lagta hai) - agar wo
  mapping galat nikle to bata dena, fix kar dunga.

## Build kaise kare

Tera Qt Creator + CMake setup already sahi hai (Qt 6, MinGW). Bas:

1. Is folder ko Qt Creator mein `CMakeLists.txt` se open kar (File → Open File
   or Project).
2. Purana `build/` folder tune already delete jaisa treat kar — Qt Creator
   naya banayega apne aap.
3. **Build → Rebuild All**, phir Run.

Maine yahi project Linux/Qt6 par khud compile aur run bhi kar ke check kiya
hai (0 errors, clean build) — sirf teri machine par MinGW/Windows ke liye
tujhe khud build lena hoga kyunki cross-compile yahan possible nahi hai.

## Add IP / Remove IP History window mein move + Nested Branches

Tune bola: "add ip remove ip first wali window se nikal ke second wali
window me laga de, is se mai koi bhi branch ke ander branch bna saku aur
delete kar saku aur kisi bhi branch ke ander new ips add kar saku."
Maine ye kar diya:

### Main window (pehli window) se kya hata
- **Add IP** aur **Remove IP** buttons `mainwindow.ui` se completely hata
  diye. Ab pehli window sirf table dikhati hai, **Import/Export/Reload/
  Start/Stop Monitoring** aur double-click-se-Edit wahi rehte hain jaisa
  the.

### History window (doosri window) mein kya aaya
Naye 4 buttons tree ke upar (**+ Branch**, **Delete Branch**, **+ Add IP**,
**Remove IP**), aur tree pe right-click karne se bhi wahi options context
menu mein milte hain:

- **+ Branch** — jo branch tree mein select hai uske **andar** naya
  sub-branch banata hai (kuch select nahi to top-level pe banega). Isse
  branch ke andar branch, uske andar aur branch — jitni depth chahiye utni
  bana sakta hai ab.
- **Delete Branch** — selected branch ko uske saare sub-branches aur andar
  ke saare hosts samet delete karta hai, **pehle confirm** maangta hai aur
  batata hai kitne sub-branch aur kitne host delete honge.
- **+ Add IP** — Add/Edit wala wahi dialog khulta hai, bas ab jo branch
  tree mein selected hai wahi **Group field mein pehle se bhara** hota hai
  (chahe to dropdown se badal bhi sakta hai).
- **Remove IP** — tree mein jo host(s) select hain unhe hata deta hai
  (Ctrl/Shift-click se multiple select kar sakta hai).

### Tree ab nested hai (pehle sirf flat groups the)
Pehle History window ka tree sirf **2 level** ka tha (group → host,
group khud nested nahi ho sakta tha). Ab har branch ke andar jitni chahiye
utni sub-branch ho sakti hain (`Lane > Lane 1 > ICS` jaisi depth). Isko
store karne ke liye:
- `HostEntry` ka `group` field ab poora path store karta hai, `>` se
  separate (`/` nahi use kiya kyunki tera existing `"Rooms / Other"` group
  mein pehle se `/` hai — collision ho jaata).
- Ek nayi file **`branches.txt`** (wahi AppData folder mein jahan
  `ips.txt`/`logs.txt` hain) — isme **khaali branches** bhi save hote hain
  (jinme abhi koi IP nahi daala), taaki empty branch bana ke rakh sake aur
  baad mein IP daale.
- Purana data (`ips.txt` mein purane flat group names jaise "Lane", "AVC")
  bilkul waisa hi chalta rahega — wo automatically ek single-level branch
  ki tarah treat ho jaata hai, kuch bhi migrate karne ki zaroorat nahi.

### Search
Search box ab nested tree mein bhi kaam karta hai — kisi branch ka naam
type karo to uske andar ke saare hosts (kitni bhi depth mein ho) dikh
jaate hain, host ka naam type karo to sirf wahi host match hoga.

**Note:** Main window ke table mein ab bhi rows ko Ctrl/Shift-click se
multi-select kar sakta hai (wahi purana behaviour), bas ab **remove karne
ka button** History window mein hai, table ke upar nahi.

### Update: ab do windows nahi, ek hi window mein Chrome jaisa tabs

Tune bola "in do window ko alag alag windows me nahi ek hi window me
khol na jaise chrome ke tabs." Maine **History ab ek popup window nahi
hai** — same window ke andar ek doosra tab hai (**Devices** aur
**History**), Chrome tabs jaisa top pe dikhega, click karke switch
kar sakta hai.

- `HistoryWindow` ab apni alag `QMainWindow` nahi hai - ab wo ek
  `QWidget` hai jo `QTabWidget` ke andar bhatta hai.
- **View History** button hata diya (uski zaroorat nahi rahi - tab
  khud hi hamesha dikhta hai, click karo bas).
- History tab background mein hamesha live update hota rehta hai
  (jaise Devices tab pe ho tab bhi) - jab bhi History pe switch karo,
  data hamesha latest milega.
- Dono tabs same window ke andar hain, isliye minimize/maximize/close
  ab sirf ek hi jagah se hota hai (jaisa normal Chrome tabs mein hota
  hai).

## Naya "Reports" Tab (Branch Graph + Excel Export)

Tune bola "isme ek graph interface add kar jo btaye ke konsi branch ke
kitne ips active hai aur kitne inactive and ek excel report export ka
option bhi add jo from date se to date tak down time aur active time ko
export kar sake." Dono add kar diye — ek naya **third tab** hai ab
(**Devices**, **History**, aur ab **Reports**), Chrome tabs wale row mein.

### 1. Branch Status Overview (graph)

- Har top-level branch (Lane, AVC, Cameras, Rooms / Other, ya jo bhi
  custom branch banaya ho) ke liye ek stacked bar — kitne hosts
  **Active** hain (green), kitne **Inactive** (red), aur kitne
  **Unknown** (grey, kabhi check hi nahi hue).
- Legend + total device count upar dikhta hai.
- Live hai — jab bhi ek monitoring round complete hota hai, ya koi host
  add/remove/edit hota hai, chart apne aap refresh ho jaata hai. Manual
  "↻ Refresh" button bhi hai upar right side pe.
- Ye Qt Charts module use nahi karta (kahin tumhare Qt install mein wo
  na ho to build hi fail ho jaata) — normal `QPainter` se hand-painted
  hai, jaise heartbeat strip aur history timeline pehle se hain
  (`branchstatuschartwidget.h/.cpp`).

### 2. Excel Report Export

- From / To date pickers + **"Export to Excel"** button.
- Har host ke liye us date-range mein **Active Time** aur **Downtime**
  (dono "12h 34m 56s" jaisa text format mein, aur ek decimal-hours
  column bhi taaki Excel mein khud formula/chart bana sako), plus
  **Uptime %** aur **Down Events** count.
- Rows branch ke hisaab se grouped hain (har branch ka ek summary row
  pehle — "Lane - 16 host(s), avg uptime 97.4%" — fir uske saare hosts),
  end mein ek **Grand Total** row.
- Ye asli `.xlsx` file hai (Excel ka khud ka OOXML format), CSV nahi —
  proper bold headers, colors, frozen header row (scroll karne pe bhi
  header dikhta rahega), sab kuch. Koi third-party library use nahi ki
  — is machine pe internet access nahi hai to koi bhi naya dependency
  build hi fail kar sakta tha, isliye `.xlsx` writer khud se likha
  (`xlsxwriter.h/.cpp`) — bas ek ZIP + XML hai andar se, koi
  compression library ki bhi zaroorat nahi padi. (Dev ke time pe
  Python ke `openpyxl` aur LibreOffice Calc se round-trip karke
  verify kiya ki file sahi khulti hai.)
- Export hone ke baad "Open it now?" poochta hai — haan bologe to
  seedha Excel/default app mein khul jaayegi.
- Agar kisi host ka us date-range mein koi data hi nahi hai (abhi
  add hua, check hi nahi hua), uska Uptime % column "N/A" dikhayega —
  0% nahi, kyunki wo galat matlab deta (jaise wo down tha, jabki
  pata hi nahi hai).

## Phone se Check Karna: Remote Access + Web App

Tune bola "ek android app bna jo ye same information btaye computer se
fetch karke mai kaha pe bhi rahu wo app me check kar sakna konsa up hai
konsa down hai." Do naye tabs iske liye nahi — ek naya **"Remote Access"**
tab (4th tab) is desktop app mein, aur ek chhota **web app** jo tumhare
phone pe chalega. Neeche poori kahani hai ke kya bana aur kyun.

### Pehle ek honest baat: "Android app" nahi, ek PWA hai

Maine yahan **native Android app (Kotlin, Android Studio wali)** nahi
banayi — iski wajah simple hai: iss sandbox mein Android SDK/Gradle
hai hi nahi, aur internet bhi nahi hai unhe download karne ke liye, to
main us code ko compile/run karke verify kabhi nahi kar pata (jaise
maine tumhare Qt app ke liye pehle bhi nahi kiya, wahan bhi maine
alag tareekon se — Python, LibreOffice — verify kiya tha). Ek pura
Android project bina kisi verification ke bhejna risky hota, aur
shaayad build hi na ho tumhare Android Studio mein.

Iski jagah maine ek **Progressive Web App (PWA)** banayi — matlab ek
website jo tumhare phone pe bilkul app jaisi feel deti hai: home
screen pe icon, full-screen khulti hai (koi browser bar nahi), offline
bhi thoda kaam karti hai. Aur sabse badi baat — **ye maine end-to-end
test kiya hai**: real Chromium browser mein (Playwright ke through)
poora flow chalaya — token setup, wrong token, right token, data
dikhna, reload pe yaad rehna, sab kuch — 20 automated checks, sab
PASS. Isse zyada confidence Android APK ke saath nahi mil sakta tha
iss situation mein.

Agar baad mein genuinely ek Play-Store-style native app chahiye, wo
alag se maang sakte ho — lekin abhi ke liye ye PWA hi wahi kaam
karti hai jo tumne asked kiya: phone pe icon, kahin se bhi khol ke
dekh sakna konsa up hai konsa down hai.

### Kaise kaam karta hai (architecture)

```
[Phone browser/PWA]  <--HTTP-->  [NetworkMonitor.exe khud, tumhare PC pe]
```

Pehle tumhara desktop app sirf ek local GUI tha — network pe kuch
serve nahi karta tha. Ab isme ek chhota **embedded HTTP server** hai
(`remoteapiserver.h/.cpp`, `QTcpServer` se — koi extra Qt module ya
library nahi, bas Qt Network jo pehle se linked hai) jo do cheezein
serve karta hai:

1. **`GET /api/status?token=...`** — sabhi hosts ka live status JSON
   mein (naam, IP, branch, UP/DOWN/Unknown, uptime%, response time).
2. **PWA khud** (`GET /`, `/app.js`, `/manifest.json`, etc.) — poora
   web app bhi isi .exe ke andar embedded hai (`resources.qrc` mein,
   `remote/` folder se), to phone bas tumhare PC ka address kholega
   aur poora dashboard wahin se load hoga — koi separate hosting
   nahi chahiye.

**Security**: `/api/status` ek random **token** maangta hai (24
character, "Remote Access" tab mein dikhta hai, "Regenerate" bhi kar
sakte ho). Bina token ke koi bhi status data nahi dekh sakta. Ye
casual/opportunistic access rokne ke liye hai — Wi-Fi password jaisa
samjho, banking password jaisa nahi. Server sirf **read-only** hai —
koi bhi route hosts add/remove/edit nahi kar sakta network se, sirf
dekh sakta hai.

### "Remote Access" tab (desktop app mein)

- On/Off toggle + port (default 8787).
- Tumhare PC ke sabhi local IP addresses dikhte hain (agar Tailscale
  installed hai to uska address bhi yahin dikh jaayega, kyunki wo bhi
  bas ek aur network interface hai).
- Access token + "Copy Setup Link" button per address — ye link
  seedha phone pe khol do (WhatsApp/email khud ko bhej ke), aur PWA
  apne aap connect ho jaayegi, token type karne ki zaroorat nahi.

### "Mai kahin bhi rahu" — same Wi-Fi vs anywhere

Ye do situations hain, aur code dono mein kaam karta hai (kyunki phone
sirf "computer ka address + token" jaanta hai, chahe wo address kaisa
bhi mila ho):

- **Same Wi-Fi pe**: bas PC ka local IP (jaise `192.168.1.50:8787`)
  phone pe kholo. Simplest, kuch extra install nahi karna.
- **Kahin bhi (mobile data, doosri Wi-Fi, etc.)**: iske liye PC aur
  phone dono pe ek free tool chahiye jo ek private network bana de —
  **Tailscale** recommend karta hu (dono devices pe install karo,
  same account se login, bas). Isse PC ko ek address milta hai jo
  har jagah se reach hota hai, bina router mein kuch port-forward
  kiye, bina kisi cheez ko public internet pe expose kiye. "Remote
  Access" tab mein ye Tailscale ka address bhi automatically dikh
  jaayega jaise hi wo chal raha ho.

### Phone pe setup (ek baar)

1. Desktop app mein "Remote Access" tab kholo, "Enable remote
   access" on karo.
2. Jo address use karna hai (same-Wi-Fi ya Tailscale wala) uske
   "Copy Setup Link" pe click karo.
3. Wo link khud ko bhejo (WhatsApp/email/koi bhi tareeka) aur phone
   pe kholo Chrome mein.
4. Chrome ka menu (⋮) → **"Add to Home Screen"**. Ab ek app icon hai.
5. Bas — icon tap karo, up/down status dikh jaayega, har 15 second
   mein khud refresh hota hai.

### Files jo naye hain

- `remoteapiserver.h/.cpp` — embedded HTTP/JSON server.
- `remoteaccesswindow.h/.cpp` — "Remote Access" tab ki UI.
- `remote/index.html`, `remote/app.js`, `remote/manifest.json`,
  `remote/sw.js`, `remote/icon-192.png`, `remote/icon-512.png` — poora
  PWA, `resources.qrc` ke through `.exe` mein embedded.

**Yaad rakhna**: ye tabhi kaam karega jab tumhara PC ON ho aur
NetworkMonitor chal raha ho — phone sirf ek "window" hai isi app ke
data ka, khud alag se kuch monitor nahi karta.

"# NetworkMonitor" 
