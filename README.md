# ImmortalWrt 25.12.2 ConnTrack APK

LuCI 实时连接监控插件。1.1.0 使用原生 C rpcd 插件和 LuCI JavaScript 页面，目标平台为 ImmortalWrt 25.12.2、mediatek/filogic、aarch64_cortex-a53。早期兼容版源自 [simonchen/luci-app-conntrack](https://github.com/simonchen/luci-app-conntrack)。

## 安装与升级

从[同一次发布](https://github.com/auto-void/luci-app-conntrack-apk/releases)下载主包、简体中文包和 `SHA256SUMS`，上传到路由器上的独立目录。这里使用第三方构建的 APK，先核对校验值和模拟安装结果，再安装。

```sh
sha256sum -c SHA256SUMS
apk add --simulate --allow-untrusted ./luci-app-conntrack-*.apk ./luci-i18n-conntrack-zh-cn-*.apk
apk add --allow-untrusted ./luci-app-conntrack-*.apk ./luci-i18n-conntrack-zh-cn-*.apk
/etc/init.d/rpcd restart
```

重新登录 LuCI，打开 **状态 → 连接跟踪**。若以前手动添加过旧版 Lua 菜单，移除当时手动创建的 `/usr/share/luci/menu.d/luci-app-conntrack-local.json` 并刷新菜单缓存。

## 采样行为

- 默认每秒刷新，可选 1、2、5、10 秒。首次采样显示累计流量，下一次根据单调时钟和字节增量计算双向速率。计数器回退、连接新建或缺少统计时显示“—”。
- 读取 `/proc/net/nf_conntrack` 和可选的 `/tmp/dhcp.leases`。保留 IPv4、IPv6、协议、状态、DHCP 主机名、地址和端口筛选、本地互访过滤、单位切换及双向排序。回复方向按逻辑反向显示，悬停可查看实际内核地址。
- 同一 rpcd 进程在 800 毫秒内共享采样，每次查询独立筛选。最多采集 8192 条连接、索引 4096 个 DHCP 名称，按速率或累计字节数保留前 1～500 行。达到连接上限并发现额外记录时提示结果截断。
- 页面隐藏后暂停自动请求。后端只在请求时采样，空闲 30 秒后释放缓存。沿用 LuCI 只读 ACL 和 `luci.conntrack snapshot`，无需内核补丁。

## 真机检查

速率依赖内核连接跟踪的字节计数。可用下面的命令查看统计开关和两次采样。

```sh
ls -l /proc/net/nf_conntrack
sysctl net.netfilter.nf_conntrack_acct
ubus -v list luci.conntrack
ubus call luci.conntrack snapshot '{"rows":5,"hide_local":false,"sort":"rate"}'
sleep 1
ubus call luci.conntrack snapshot '{"rows":5,"hide_local":false,"sort":"rate"}'
```

将 [router-bench.uc](scripts/router-bench.uc) 复制到路由器的 `/tmp`，关闭其他监控页面后执行 `ucode /tmp/router-bench.uc`。脚本需要 ucode 的 fs 和 ubus 模块，以默认 50 行、隐藏本地互访的条件连续请求 30 次。输出包括连接数量范围、ubus 调用的 P50/P95/最大耗时、超过一秒的请求数、平均采样间隔，以及整个 rpcd 进程占一个 CPU 核心的平均百分比。其他同时运行的 RPC 也会计入 CPU。

## 自动化测试

在安装 GCC、Python 3 和 Bash 的 Linux 主机上运行 `bash tests/host.sh`。该脚本使用 ASan 和 UBSan 检查回归用例，再以 100、711、1000、3000、5000 和 8192 条连接分别运行 41 次计时采样。每次重读文件，使用反序排列的连接和递增计数器验证历史匹配。711 条连接的主机 P95 超过 50 ms 会令测试失败。

GitHub Actions 还会从历史提交 `f8c528a` 取出 1.0.4-r4，使用与固件匹配的 ucode 版本做分段计时。发布附件 `BENCHMARK.txt` 记录同一台 x86 主机上的文件读取、解析、速率计算、主机名、筛选与排序耗时。真机内核生成连接表、ubus 传输和浏览器渲染需要另行实测。

CI 校验 SDK 的 SHA-256，交叉编译并解包两个 APK。QEMU 使用目标 musl 和 libubox 加载包内的 ARM64 插件，以模拟连接表和 ubus 传输回调验证实际的 RPC 方法、字段、速率、NAT 地址、筛选和 500 行输出。
