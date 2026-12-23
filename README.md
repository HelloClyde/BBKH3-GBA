# GameBoy · 步步高 H3 V2.00

独立的 H3 模拟器项目。GBA 默认使用 gpSP MIPS JIT，GB 和 GBC 使用 gnuboy。操作界面沿用 H2 版，H3 启动、系统调用和打包依赖[BBKH3-SDK](https://github.com/HelloClyde/BBKH3-SDK)。随包只提供自制测试程序，游戏请使用自己有权使用的文件。

默认使用整数 2 倍居中显示，GBA 画面为 480×320。暂停后可切换为 3 倍（720×480），此时按键会叠加在画面两侧。支持游戏内存档、即时存读档、按键映射和单点触控。

## 安装与首次运行

在 [GitHub Actions](https://github.com/HelloClyde/BBKH3-GBA/actions/workflows/build.yml) 打开成功的构建，下载 BBKH3-GBA 产物。解压其中的 BBKH3-GBA-install.zip。

1. 关闭 H3，用读卡器接入系统卡，确认已备份。在 [H3 系统卡管理器](https://github.com/HelloClyde/BBKH3-CardManager) 中选“安装 BUA”，选择 GameBoy.bua，核对标题 GameBoy 和编号 274。目标目录为机内 B:\应用\程序。无需替换系统恢复文件。
2. 将 GBA 文件夹复制到系统卡在 Windows 下可见的数据卷根目录，或外置 TF 卡根目录。H3 路径为 D:\GBA 或 E:\GBA。不要把电脑的 D 盘误当作机器的 D 盘。支持 .gba、.gb、.gbc 文件，压缩包请先解压。
3. 管理器 1.1.0 及以上版本 会自动同步图标。旧安装缺图标可点“同步桌面图标”。安全弹出并装回卡。在“工具”第二页打开 GameBoy，进入 H3 原厂文件选择器，起始目录为 D:\GBA。可切换到 E 盘或进入子目录，选中游戏并确认。取消选择会退出 GameBoy。
4. 打开新版 H3TEST.gba。红底上的色块平时为蓝色，只按方向为青色，只按 A 或 B 为绿色，方向加 A 或 B 为黄色。松开一个按键应显示另一个按键的颜色。右上角暂停页会显示 GBA JIT 或 GBA 解释器，以及本局游戏按键收到的触点峰值。选“退出游戏”正常保存。测试程序无需下载 BIOS。

## 操作

| 位置或按键 | 功能 |
| --- | --- |
| 左侧十字键、左下 SELECT / START | 方向、选择和开始 |
| 右侧 A / B、右上角双竖线 | 动作、暂停 |
| 暂停菜单 | 继续、按键映射、三个即时存读档槽、显示、声音、更换游戏、退出 |
| 更换游戏 | 保存并关闭当前游戏，再从上次的游戏目录打开系统选择器。取消后退出应用 |
| 实体键默认映射 | 右键为 A，搜索为 B，左键空置，Home 暂停。旧配置首次使用时更新四个侧键，保留音量、画面和存档 |
| 暂停菜单实体键 | 右键选择下一项，搜索确认，Home 返回上一级或继续。Home 始终保留，其他键可在“按键映射”中修改 |

单点操作时，按住屏幕方向并用实体右键或搜索键触发 A 或 B。实体按键不计入触点峰值。

JIT 代码缓存约 2.38 MiB。分配失败、跳转范围不符或预留 ROM 缓存失败时会回退到解释器。新游戏默认开启实验性声音，初始软件音量为 50%。已有游戏沿用保存的设置，可从暂停菜单调整。随包的 H3TEST.gba 没有音轨，只用于检查显示和输入。

## 保存与排错

游戏目录需要可写。普通存档以游戏完整文件名加 .s0 或 .s1 保存，同一游戏的 .cfg、.rtc 和 .st1 至 .st3 也使用轮换文件。请一起备份，改名时保留游戏名与附属文件之间的对应关系。这些文件含校验头。全局按键显示设置位于 D:\GBA，运行日志为 D:\GBA\h3gba.log，每次启动会重新创建。若启动失败，请在下次打开前保留该日志或拍下屏幕提示。

## 从源代码构建

使用 Windows x64、Python 3.11 或 3.12。以下命令会检出三个固定版本的子模块，并通过 SDK 脚本下载和校验 GCC 15.2.0 裸机工具链。

~~~powershell
git clone --recurse-submodules https://github.com/HelloClyde/BBKH3-GBA.git
cd BBKH3-GBA
python -m pip install -r requirements.txt
$env:H3_TOOLCHAIN = ./vendor/h3-sdk/scripts/setup-toolchain.ps1
python -B tools/build.py
python -B tests/make_test_rom.py
python -B tests/integer_lcd.py
python -B tests/mxu_row.py
python -B tests/smoke_bua.py
~~~

已有仓库可运行 git submodule update --init。GitHub 的 Download ZIP 不包含子模块，离线源码请用构建产物中的 BBKH3-GBA-source.zip，解压后从安装 Python 依赖开始。已有工具链可将 H3_TOOLCHAIN 指向包含 mipsel-none-elf-gcc、g++、objcopy 和 nm 的 bin 目录。默认 SDK 位于 vendor/h3-sdk，可用 H3_SDK 指定本地 SDK 目录。

输出为 dist/GameBoy.bua、同名 SHA-256 文件和 dist/GBA/H3TEST.gba。编译不访问网络。核心源代码在 third_party 下，适配脚本只修改 build 中的副本。来源和授权见 NOTICE.md 与 LICENSE。

单独构建解释器可运行 python tools/build.py --core interpreter，输出 build/release-interpreter/GameBoy.bua，不会覆盖默认版。

## 已验证的范围

离线测试从最终 BUA 读入 MIPS 程序，实际运行模拟器和自制 ROM。GUIOS、文件、时钟、音频服务由测试提供。覆盖 GBA、GB、GBC、4 MiB 填充的 GBA 样本、系统选择器返回完整路径或文件名、暂停、即时存读档、PCM 数据提交和 SRAM 回读。系统卡管理器已在临时镜像上完成安装及回读。

H3 V2.00 真机已确认桌面图标、启动、原厂文件选择器、游戏画面和长按与暂停菜单。第 4 版移除了每帧最多 4096 次的忙等轮询。游戏输入保留短按两个模拟帧，虚拟键高亮独立保留两次实际绘制。

第 8 版在默认 2 倍显示下按行比较原始像素，复用完全相同的行。按键高亮与游戏画面分区更新，原厂窗口绘图异常时保留整屏回退。3 倍模式控件不变时复用背景。正式版在游戏期间缓冲日志，到暂停、退出或缓冲满时写出，异常断电可能丢失最后一段诊断记录。ROWS_V8 显示累计复用和转换行数。持续按键及音频压力测试见 tests/pressure.py。

第 7 版限制每轮输入最多处理一条触摸移动消息，按键状态不变时复用整数缩放的控件图层。GBA 开声音且选用自动档时，模拟速度低于每秒 52 帧会从跳 1 帧切到跳 2 帧，达到每秒 60 帧切回。音频在显示之前提交，日志中 ADAPT_V7 记录切换次数，PCM_V7 记录设备忙和等待次数。ROM 缓存按内存余量扩展，首次加载可能变慢。运行 python tests/pressure.py 检查持续触摸、音频恢复和跳帧。

默认整数 2 倍，GBA 为 480×320，GB/GBC 为 320×288。第二档整数 3 倍，GBA 为 720×480，GB/GBC 为 480×432。直接读取核心原图，2 倍时控件在两侧，GBA 3 倍时按键叠加。tests/integer_lcd.py 可逐像素验证输出。首次进入游戏时对三种 MXU 行转换分别试算并与普通转换比较。VIDEO_V8 的 mxu=1 表示试算通过。若日志停在 MXU_BEGIN 或显示异常，在系统卡可见分区的 GBA 文件夹新建空文件 NO_MXU.TXT 即可跳过指令试算，使用普通转换。居中小窗的控件未变化时只提交画面中央区域。IPU 尚未接入。真机兼容性和加速幅度待验证。

运行 python tests/mxu_row.py 可离线检查最终包中的 MXU 行转换，覆盖 RGB565 的全部 65536 色和水平采样。测试采用软件指令模型，无法测量 H3 上的执行时间。

日志中 INPUT_V3 记录主动轮询次数、后台跳过次数、窗口消息数和最近的非零事件。PEN_V3 和 KEY_V3 只记录最早几次触摸和按键。PACE_V4 记录本次开始或继续游戏以来的模拟帧数、日历秒差、系统计时差和等待次数。wall_s 只有整秒精度，建议连续运行至少 15 秒再暂停。

WAVE_V4 记录 22050 Hz 双声道输出、系统音量档位、映射值和通道音量设置的返回值。AUDIO_V3 的 sent 为固件接受的音频帧数，peak 为软件音量调整后的峰值，dropped 为缓冲区满时丢弃的帧数。提交成功不能证明扬声器已出声。程序没有修改系统音量，测试时请确认 H3 本身没有静音。

若仍黑屏，请保留 h3gba.log 的 LCD_V2 行。video 是已提交的画面数，sample 是最近一次抽查的画面序号（含加载页），src 和 dst 是十进制 RGB 值。status 为 1 表示中心像素一致，2 表示备用绘制后恢复，0 表示未能读取，负数表示不匹配。此记录仅在第 1、4、60、300 次提交游戏画面时写入。

离线测试跟踪动态生成的 MIPS 指令，覆盖 ARM 和 Thumb 切换、改写 IWRAM 后再次执行、低内存回退、模拟双按下事件和触屏加实体键。可选的 tests/firmware_input.py 接受自行提供的 V2.00 加载后内核镜像，复核缓存服务顺序、FocalTech 双坐标解析和两条输入接口的返回范围。测试没有模拟真实硬件缓存时序。

原厂文件选择器的可选验证命令为 python tests/firmware_picker.py 路径\guios.bin。需要自行提供匹配的 H3 V2.00 原厂文件。该测试在内存里执行实际固件的扩展名解析、选中结果生成、文件名复制例程，模拟列表控件消息。覆盖选中第二个文件、E 盘子目录中文路径、游戏运行及更换游戏时取消。不包含 GUIOS 文件。
