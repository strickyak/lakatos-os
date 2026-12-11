package main

import (
	"bufio"
	"bytes"
	"encoding/base64"
	"flag"
	"fmt"
	"io"
	"os"
	"os/signal"
	"path"
	"path/filepath"
	"strconv"
	"strings"
	"sync"
	"sync/atomic"
	"syscall"
	"time"
)

type FuseRemoteEntry struct {
	Name  string
	IsDir bool
	Size  int64
	Mtime int64
}

type fuseRpcReply struct {
	ok      bool
	errCode string
	rest    string
	entries []FuseRemoteEntry
}

type TetherBridge struct {
	portMu     sync.Mutex
	activePort io.ReadWriteCloser

	rpcMu      sync.Mutex
	seqCounter uint64

	pendMu    sync.Mutex
	pendSeq   string
	pendEnts  []FuseRemoteEntry
	pendReply chan fuseRpcReply

	pcNetMu  sync.RWMutex
	pcNetDir string
}

func NewTetherBridge() *TetherBridge {
	return &TetherBridge{}
}

func (b *TetherBridge) SetPcNetDir(dir string) {
	b.pcNetMu.Lock()
	b.pcNetDir = dir
	b.pcNetMu.Unlock()
}

func (b *TetherBridge) getPcNetDir() string {
	b.pcNetMu.RLock()
	defer b.pcNetMu.RUnlock()
	return b.pcNetDir
}

func (b *TetherBridge) SetPort(p io.ReadWriteCloser) {
	b.portMu.Lock()
	b.activePort = p
	b.portMu.Unlock()
}

func (b *TetherBridge) WriteLine(line string) error {
	clean := strings.TrimRight(line, "\r\n") + "\n"
	b.portMu.Lock()
	defer b.portMu.Unlock()
	if b.activePort == nil {
		return fmt.Errorf("serial port not connected")
	}
	raw := []byte(clean)
	// Pace writes > 256 bytes so USB-UART (CH340/CP2102) + ESP32 128-byte UART0
	// hardware FIFO without RTS/CTS never overruns at 921600 baud.
	const sliceSz = 256
	for off := 0; off < len(raw); off += sliceSz {
		end := off + sliceSz
		if end > len(raw) {
			end = len(raw)
		}
		if _, err := b.activePort.Write(raw[off:end]); err != nil {
			return err
		}
		if end < len(raw) {
			time.Sleep(600 * time.Microsecond)
		}
	}
	return nil
}

func (b *TetherBridge) handleFuseLine(line string) {
	line = strings.TrimRight(line, "\r\n")
	if strings.HasPrefix(line, "@@FUSE_ENT ") {
		// Format: @@FUSE_ENT <seq> <isDir:0|1> <size> <mtime> <name>
		rest := strings.TrimSpace(line[len("@@FUSE_ENT "):])
		parts := strings.SplitN(rest, " ", 5)
		if len(parts) < 5 {
			return
		}
		seq := parts[0]
		isDir := parts[1] == "1"
		sz, _ := strconv.ParseInt(parts[2], 10, 64)
		mt, _ := strconv.ParseInt(parts[3], 10, 64)
		name := parts[4]

		b.pendMu.Lock()
		if b.pendSeq == seq {
			b.pendEnts = append(b.pendEnts, FuseRemoteEntry{
				Name:  name,
				IsDir: isDir,
				Size:  sz,
				Mtime: mt,
			})
		}
		b.pendMu.Unlock()
		return
	}

	if strings.HasPrefix(line, "@@FUSE ") {
		// Format: @@FUSE <seq> OK [rest...]  OR  @@FUSE <seq> ERR <code...>
		rest := strings.TrimSpace(line[len("@@FUSE "):])
		parts := strings.SplitN(rest, " ", 3)
		if len(parts) < 2 {
			return
		}
		seq := parts[0]
		status := parts[1]
		tail := ""
		if len(parts) == 3 {
			tail = parts[2]
		}

		b.pendMu.Lock()
		if b.pendSeq == seq && b.pendReply != nil {
			rep := fuseRpcReply{
				ok:      status == "OK",
				errCode: tail,
				rest:    tail,
				entries: b.pendEnts,
			}
			ch := b.pendReply
			b.pendSeq = ""
			b.pendEnts = nil
			b.pendReply = nil
			b.pendMu.Unlock()
			ch <- rep
			return
		}
		b.pendMu.Unlock()
	}
}

func (b *TetherBridge) callFuse(cmd string, timeout time.Duration) (fuseRpcReply, error) {
	b.rpcMu.Lock()
	defer b.rpcMu.Unlock()

	seqNum := atomic.AddUint64(&b.seqCounter, 1)
	seq := strconv.FormatUint(seqNum, 10)
	ch := make(chan fuseRpcReply, 1)

	b.pendMu.Lock()
	b.pendSeq = seq
	b.pendEnts = nil
	b.pendReply = ch
	b.pendMu.Unlock()

	defer func() {
		b.pendMu.Lock()
		if b.pendSeq == seq {
			b.pendSeq = ""
			b.pendEnts = nil
			b.pendReply = nil
		}
		b.pendMu.Unlock()
	}()

	wireCmd := fmt.Sprintf("\n@FUSE %s %s", seq, cmd)
	if err := b.WriteLine(wireCmd); err != nil {
		return fuseRpcReply{}, err
	}

	select {
	case rep := <-ch:
		if !rep.ok {
			if rep.errCode == "ENOMEDIUM" {
				return rep, fmt.Errorf("no MicroSD card mounted at /sd (ENOMEDIUM)")
			}
			return rep, fmt.Errorf("fuse remote error: %s", rep.errCode)
		}
		return rep, nil
	case <-time.After(timeout):
		return fuseRpcReply{}, fmt.Errorf("fuse serial timeout (%s)", cmd)
	}
}

func (b *TetherBridge) callFuseRetry(cmd string, timeout time.Duration, attempts int) (fuseRpcReply, error) {
	if attempts < 1 {
		attempts = 1
	}
	var lastRep fuseRpcReply
	var lastErr error
	for i := 0; i < attempts; i++ {
		if i > 0 {
			_ = b.WriteLine("")
			time.Sleep(80 * time.Millisecond)
		}
		rep, err := b.callFuse(cmd, timeout)
		if err == nil {
			return rep, nil
		}
		lastRep = rep
		lastErr = err
		if !strings.Contains(err.Error(), "fuse serial timeout") {
			return rep, err
		}
	}
	return lastRep, lastErr
}

func (b *TetherBridge) FusePushBegin() {
	// Best-effort: exits any running app (Ctrl-C) and inhibits CYD background
	// UI/Wi-Fi/ambient tasks during push. Older kernels return ENOSYS, which is fine.
	_ = b.WriteLine("\x03")
	_, _ = b.callFuse("PUSH_BEGIN", 1500*time.Millisecond)
}

func (b *TetherBridge) FusePushEnd() {
	_, _ = b.callFuse("PUSH_END", 2500*time.Millisecond)
}

func (b *TetherBridge) FuseStat(vfsPath string) (FuseRemoteEntry, error) {
	rep, err := b.callFuseRetry("STAT "+vfsPath, 4*time.Second, 3)
	if err != nil {
		return FuseRemoteEntry{}, err
	}
	fields := strings.Fields(rep.rest)
	if len(fields) < 3 {
		return FuseRemoteEntry{}, fmt.Errorf("malformed STAT reply: %q", rep.rest)
	}
	isDir := fields[0] == "1"
	sz, _ := strconv.ParseInt(fields[1], 10, 64)
	mt, _ := strconv.ParseInt(fields[2], 10, 64)
	return FuseRemoteEntry{
		Name:  path.Base(vfsPath),
		IsDir: isDir,
		Size:  sz,
		Mtime: mt,
	}, nil
}

func (b *TetherBridge) FuseLs(vfsPath string) ([]FuseRemoteEntry, error) {
	rep, err := b.callFuse("LS "+vfsPath, 15*time.Second)
	if err != nil {
		return nil, err
	}
	return rep.entries, nil
}

func (b *TetherBridge) FuseReadChunk(vfsPath string, offset, length uint32) ([]byte, error) {
	cmd := fmt.Sprintf("READ %s %d %d", vfsPath, offset, length)
	rep, err := b.callFuse(cmd, 8*time.Second)
	if err != nil {
		return nil, err
	}
	fields := strings.Fields(rep.rest)
	if len(fields) < 2 {
		return nil, fmt.Errorf("malformed READ reply: %q", rep.rest)
	}
	got, _ := strconv.Atoi(fields[0])
	if got <= 0 || fields[1] == "-" {
		return nil, nil
	}
	raw, err := base64.StdEncoding.DecodeString(fields[1])
	if err != nil {
		return nil, err
	}
	if len(raw) > got {
		raw = raw[:got]
	}
	return raw, nil
}

func (b *TetherBridge) FuseWriteChunk(vfsPath, mode string, offset uint32, data []byte) error {
	b64 := "-"
	if len(data) > 0 {
		b64 = base64.StdEncoding.EncodeToString(data)
	}
	cmd := fmt.Sprintf("WRITE %s %s %d %s", vfsPath, mode, offset, b64)
	_, err := b.callFuseRetry(cmd, 5*time.Second, 4)
	return err
}

func (b *TetherBridge) FuseCommit(vfsPath string) error {
	_, err := b.callFuseRetry("COMMIT "+vfsPath, 6*time.Second, 3)
	return err
}

func (b *TetherBridge) FuseRm(vfsPath string) error {
	_, err := b.callFuse("RM "+vfsPath, 6*time.Second)
	return err
}

func (b *TetherBridge) FuseMkdir(vfsPath string) error {
	_, err := b.callFuseRetry("MKDIR "+vfsPath, 4*time.Second, 3)
	return err
}

func (b *TetherBridge) FuseRmdir(vfsPath string) error {
	_, err := b.callFuse("RMDIR "+vfsPath, 6*time.Second)
	return err
}

// resolvePcNetPath safely maps a CYD /net sub-path (starting with "/") under rootDir.
func resolvePcNetPath(rootDir, subPath string) (string, error) {
	if rootDir == "" {
		return "", os.ErrNotExist
	}
	rootAbs, err := filepath.Abs(rootDir)
	if err != nil {
		return "", err
	}
	cleaned := path.Clean("/" + strings.TrimSpace(subPath))
	if strings.Contains(cleaned, "..") {
		return "", os.ErrPermission
	}
	relSub := strings.TrimPrefix(cleaned, "/")
	target := filepath.Join(rootAbs, filepath.FromSlash(relSub))
	rel, err := filepath.Rel(rootAbs, target)
	if err != nil || rel == ".." || strings.HasPrefix(rel, ".."+string(os.PathSeparator)) {
		return "", os.ErrPermission
	}
	return target, nil
}

func pcNetErrCode(err error) string {
	if err == nil {
		return "OK"
	}
	if os.IsNotExist(err) {
		return "ENOENT"
	}
	if os.IsPermission(err) {
		return "EACCES"
	}
	if os.IsExist(err) {
		return "EEXIST"
	}
	return "EIO"
}

func (b *TetherBridge) handlePcNetLine(line string) {
	// Format: @@PCNET <seq> <op> [args...]
	line = strings.TrimRight(line, "\r\n")
	if !strings.HasPrefix(line, "@@PCNET ") {
		return
	}
	rest := strings.TrimSpace(line[len("@@PCNET "):])
	parts := strings.SplitN(rest, " ", 3)
	if len(parts) < 2 {
		return
	}
	seq := parts[0]
	op := parts[1]
	args := ""
	if len(parts) == 3 {
		args = strings.TrimSpace(parts[2])
	}

	replyErr := func(code string) {
		_ = b.WriteLine(fmt.Sprintf("@PCNET %s ERR %s", seq, code))
	}
	replyOk := func(tail string) {
		if tail == "" {
			_ = b.WriteLine(fmt.Sprintf("@PCNET %s OK", seq))
		} else {
			_ = b.WriteLine(fmt.Sprintf("@PCNET %s OK %s", seq, tail))
		}
	}

	rootDir := b.getPcNetDir()
	if rootDir == "" {
		replyErr("ENODEV")
		return
	}

	switch op {
	case "STAT":
		target, err := resolvePcNetPath(rootDir, args)
		if err != nil {
			replyErr("EINVAL")
			return
		}
		fi, err := os.Stat(target)
		if err != nil {
			replyErr(pcNetErrCode(err))
			return
		}
		isDir := 0
		sz := fi.Size()
		if fi.IsDir() {
			isDir = 1
			sz = 4096
		}
		replyOk(fmt.Sprintf("%d %d %d", isDir, sz, fi.ModTime().Unix()))

	case "LS":
		target, err := resolvePcNetPath(rootDir, args)
		if err != nil {
			replyErr("EINVAL")
			return
		}
		ents, err := os.ReadDir(target)
		if err != nil {
			replyErr(pcNetErrCode(err))
			return
		}
		count := 0
		for _, de := range ents {
			nm := de.Name()
			if nm == "" || strings.ContainsAny(nm, "\r\n") {
				continue
			}
			info, ierr := de.Info()
			if ierr != nil {
				continue
			}
			isDir := 0
			sz := info.Size()
			if de.IsDir() {
				isDir = 1
				sz = 0
			}
			_ = b.WriteLine(fmt.Sprintf("@PCNET_ENT %s %d %d %d %s",
				seq, isDir, sz, info.ModTime().Unix(), nm))
			count++
		}
		replyOk(strconv.Itoa(count))

	case "READ":
		// args: <subPath> <offset> <len>
		spLen := strings.LastIndex(args, " ")
		if spLen <= 0 {
			replyErr("EINVAL")
			return
		}
		reqLen, err1 := strconv.Atoi(strings.TrimSpace(args[spLen+1:]))
		beforeLen := strings.TrimSpace(args[:spLen])
		spOff := strings.LastIndex(beforeLen, " ")
		if spOff <= 0 || err1 != nil || reqLen < 0 {
			replyErr("EINVAL")
			return
		}
		offset, err2 := strconv.ParseInt(strings.TrimSpace(beforeLen[spOff+1:]), 10, 64)
		subPath := strings.TrimSpace(beforeLen[:spOff])
		if err2 != nil || offset < 0 {
			replyErr("EINVAL")
			return
		}
		if reqLen > 2048 {
			reqLen = 2048
		}
		if reqLen == 0 {
			replyOk("0 -")
			return
		}
		target, err := resolvePcNetPath(rootDir, subPath)
		if err != nil {
			replyErr("EINVAL")
			return
		}
		f, err := os.Open(target)
		if err != nil {
			replyErr(pcNetErrCode(err))
			return
		}
		defer f.Close()
		buf := make([]byte, reqLen)
		n, rerr := f.ReadAt(buf, offset)
		if rerr != nil && rerr != io.EOF {
			replyErr(pcNetErrCode(rerr))
			return
		}
		if n <= 0 {
			replyOk("0 -")
			return
		}
		replyOk(fmt.Sprintf("%d %s", n, base64.StdEncoding.EncodeToString(buf[:n])))

	case "WRITE":
		// args: <subPath> <mode:W|A> <offset> <b64>
		spB64 := strings.LastIndex(args, " ")
		if spB64 <= 0 {
			replyErr("EINVAL")
			return
		}
		b64Str := strings.TrimSpace(args[spB64+1:])
		beforeB64 := strings.TrimSpace(args[:spB64])
		spOff := strings.LastIndex(beforeB64, " ")
		if spOff <= 0 {
			replyErr("EINVAL")
			return
		}
		offset, err1 := strconv.ParseInt(strings.TrimSpace(beforeB64[spOff+1:]), 10, 64)
		beforeOff := strings.TrimSpace(beforeB64[:spOff])
		spMode := strings.LastIndex(beforeOff, " ")
		if spMode <= 0 || err1 != nil || offset < 0 {
			replyErr("EINVAL")
			return
		}
		mode := strings.TrimSpace(beforeOff[spMode+1:])
		subPath := strings.TrimSpace(beforeOff[:spMode])
		target, err := resolvePcNetPath(rootDir, subPath)
		if err != nil {
			replyErr("EINVAL")
			return
		}
		var raw []byte
		if b64Str != "-" && b64Str != "" {
			raw, err = base64.StdEncoding.DecodeString(b64Str)
			if err != nil {
				replyErr("EINVAL")
				return
			}
		}
		flags := os.O_CREATE | os.O_WRONLY
		if mode == "W" && offset == 0 {
			flags |= os.O_TRUNC
		}
		f, err := os.OpenFile(target, flags, 0o644)
		if err != nil {
			replyErr(pcNetErrCode(err))
			return
		}
		if len(raw) > 0 {
			_, err = f.WriteAt(raw, offset)
		}
		cerr := f.Close()
		if err != nil {
			replyErr(pcNetErrCode(err))
			return
		}
		if cerr != nil {
			replyErr(pcNetErrCode(cerr))
			return
		}
		replyOk("")

	case "MKDIR":
		// args: <subPath> <parents:0|1>
		sp := strings.LastIndex(args, " ")
		if sp <= 0 {
			replyErr("EINVAL")
			return
		}
		parents := strings.TrimSpace(args[sp+1:]) == "1"
		subPath := strings.TrimSpace(args[:sp])
		target, err := resolvePcNetPath(rootDir, subPath)
		if err != nil {
			replyErr("EINVAL")
			return
		}
		if parents {
			err = os.MkdirAll(target, 0o755)
		} else {
			err = os.Mkdir(target, 0o755)
		}
		if err != nil {
			replyErr(pcNetErrCode(err))
			return
		}
		replyOk("")

	case "RMDIR":
		target, err := resolvePcNetPath(rootDir, args)
		if err != nil {
			replyErr("EINVAL")
			return
		}
		fi, err := os.Stat(target)
		if err != nil {
			replyErr(pcNetErrCode(err))
			return
		}
		if !fi.IsDir() {
			replyErr("ENOTDIR")
			return
		}
		if err := os.Remove(target); err != nil {
			replyErr(pcNetErrCode(err))
			return
		}
		replyOk("")

	case "RM":
		target, err := resolvePcNetPath(rootDir, args)
		if err != nil {
			replyErr("EINVAL")
			return
		}
		fi, err := os.Stat(target)
		if err != nil {
			replyErr(pcNetErrCode(err))
			return
		}
		if fi.IsDir() {
			replyErr("EISDIR")
			return
		}
		if err := os.Remove(target); err != nil {
			replyErr(pcNetErrCode(err))
			return
		}
		replyOk("")

	case "DU":
		target, err := resolvePcNetPath(rootDir, args)
		if err != nil {
			replyErr("EINVAL")
			return
		}
		var sum int64
		err = filepath.Walk(target, func(_ string, info os.FileInfo, werr error) error {
			if werr != nil {
				return werr
			}
			if !info.IsDir() {
				sum += info.Size()
			}
			return nil
		})
		if err != nil {
			replyErr(pcNetErrCode(err))
			return
		}
		replyOk(strconv.FormatInt(sum, 10))

	default:
		replyErr("EINVAL")
	}
}

// ReadPortLoop reads serial output from port, intercepts @@FUSE response lines
// and @@PCNET requests, and forwards any other serial bytes to passthrough
// (if non-nil).
func (b *TetherBridge) ReadPortLoop(port io.Reader, passthrough io.Writer) {
	buf := make([]byte, 4096)
	var lineBuf bytes.Buffer
	capturingProto := false
	const fusePrefix = "@@FUSE"
	const pcNetPrefix = "@@PCNET"
	maxPrefixLen := len(pcNetPrefix)

	matchesPrefix := func(s string) bool {
		if len(s) <= len(fusePrefix) && fusePrefix[:len(s)] == s {
			return true
		}
		if len(s) <= len(pcNetPrefix) && pcNetPrefix[:len(s)] == s {
			return true
		}
		return strings.HasPrefix(s, fusePrefix) || strings.HasPrefix(s, pcNetPrefix)
	}

	for {
		n, rerr := port.Read(buf)
		if n > 0 {
			var outBytes []byte
			for _, ch := range buf[:n] {
				if !capturingProto {
					if ch == '@' {
						capturingProto = true
						lineBuf.Reset()
						lineBuf.WriteByte(ch)
					} else {
						outBytes = append(outBytes, ch)
					}
					continue
				}

				lineBuf.WriteByte(ch)
				if lineBuf.Len() <= maxPrefixLen {
					if !matchesPrefix(lineBuf.String()) {
						raw := lineBuf.Bytes()
						if ch == '@' && len(raw) > 1 {
							outBytes = append(outBytes, raw[:len(raw)-1]...)
							lineBuf.Reset()
							lineBuf.WriteByte('@')
						} else {
							outBytes = append(outBytes, raw...)
							lineBuf.Reset()
							capturingProto = false
						}
					}
					continue
				}

				if ch == '\n' {
					line := lineBuf.String()
					lineBuf.Reset()
					capturingProto = false
					if strings.HasPrefix(line, fusePrefix) {
						b.handleFuseLine(line)
					} else if strings.HasPrefix(line, pcNetPrefix+" ") {
						go b.handlePcNetLine(line)
					} else {
						outBytes = append(outBytes, []byte(line)...)
					}
				}
			}
			if len(outBytes) > 0 && passthrough != nil {
				_, _ = passthrough.Write(outBytes)
			}
		}
		if rerr != nil {
			break
		}
	}
}

// WaitUntilReady polls STAT /flash (and STAT /net if vfsDest is under /net)
// until the Lakatos serial @FUSE handler and required backend are ready
// (handling any boot/Wi-Fi delay if opening the serial port reset the ESP32).
func (b *TetherBridge) WaitUntilReady(vfsDest string, timeout time.Duration) error {
	deadline := time.Now().Add(timeout)
	var lastErr error
	flashReady := false
	cleaned, _, _ := normalizeVfsDest(vfsDest)
	needNet := cleaned == "/net" || strings.HasPrefix(cleaned, "/net/")

	for time.Now().Before(deadline) {
		if !flashReady {
			_, err := b.callFuse("STAT /flash", 800*time.Millisecond)
			if err != nil {
				lastErr = err
				time.Sleep(150 * time.Millisecond)
				continue
			}
			flashReady = true
		}
		if needNet {
			_, err := b.callFuse("LS /net", 2500*time.Millisecond)
			if err != nil {
				lastErr = err
				time.Sleep(300 * time.Millisecond)
				continue
			}
		}
		return nil
	}
	if lastErr == nil {
		lastErr = fmt.Errorf("timeout")
	}
	return fmt.Errorf("device did not become ready for %s over serial: %w", vfsDest, lastErr)
}

func normalizeVfsDest(rawDest string) (cleaned string, trailingSlash bool, err error) {
	s := strings.TrimSpace(strings.ReplaceAll(rawDest, "\\", "/"))
	if s == "" {
		return "", false, fmt.Errorf("empty VFS destination path")
	}
	if !strings.HasPrefix(s, "/") {
		s = "/" + s
	}
	trailingSlash = strings.HasSuffix(s, "/")
	cleaned = path.Clean(s)
	validRoot := cleaned == "/flash" || strings.HasPrefix(cleaned, "/flash/") ||
		cleaned == "/sd" || strings.HasPrefix(cleaned, "/sd/") ||
		cleaned == "/net" || strings.HasPrefix(cleaned, "/net/")
	if !validRoot {
		return "", false, fmt.Errorf("VFS destination %q must start with /flash, /sd, or /net", rawDest)
	}
	return cleaned, trailingSlash, nil
}

// ensureVfsDirChain creates every missing VFS directory along dirPath top-down
// (so both LittleFS/SD and HTTP Superhighway /net get parent dirs before children)
// and caches verified directories in madeDirs when non-nil.
func (b *TetherBridge) ensureVfsDirChain(dirPath string, madeDirs map[string]bool) {
	cleaned := path.Clean(dirPath)
	if cleaned == "/" || cleaned == "." || cleaned == "/flash" || cleaned == "/sd" || cleaned == "/net" {
		return
	}
	if madeDirs != nil && madeDirs[cleaned] {
		return
	}
	parts := strings.Split(strings.TrimPrefix(cleaned, "/"), "/")
	if len(parts) <= 1 {
		return
	}
	cur := "/" + parts[0]
	for i := 1; i < len(parts); i++ {
		cur += "/" + parts[i]
		if madeDirs != nil && madeDirs[cur] {
			continue
		}
		if st, err := b.FuseStat(cur); err != nil || !st.IsDir {
			_ = b.FuseMkdir(cur)
		}
		if madeDirs != nil {
			madeDirs[cur] = true
		}
	}
}

// PushBytes uploads data (originally from srcBaseName, which may be a relative
// slash-separated subpath such as "langs/apl/README.md") to vfsDest in the
// Lakatos VFS using chunked @FUSE WRITE + COMMIT commands, returning the
// resolved destination file path in the VFS.
func (b *TetherBridge) PushBytes(srcBaseName string, data []byte, vfsDest string) (string, error) {
	return b.pushBytesWithCache(srcBaseName, data, vfsDest, nil)
}

func (b *TetherBridge) pushBytesWithCache(srcBaseName string, data []byte, vfsDest string, madeDirs map[string]bool) (string, error) {
	cleaned, trailingSlash, err := normalizeVfsDest(vfsDest)
	if err != nil {
		return "", err
	}

	targetPath := cleaned
	if trailingSlash || strings.Contains(srcBaseName, "/") ||
		cleaned == "/flash" || cleaned == "/sd" || cleaned == "/net" {
		targetPath = path.Join(cleaned, srcBaseName)
	} else if st, err := b.FuseStat(cleaned); err == nil && st.IsDir {
		targetPath = path.Join(cleaned, srcBaseName)
	}

	b.ensureVfsDirChain(path.Dir(targetPath), madeDirs)

	const maxChunk = 512
	if len(data) == 0 {
		if err := b.FuseWriteChunk(targetPath, "W", 0, nil); err != nil {
			return targetPath, err
		}
	} else {
		for offset := 0; offset < len(data); offset += maxChunk {
			end := offset + maxChunk
			if end > len(data) {
				end = len(data)
			}
			mode := "A"
			if offset == 0 {
				mode = "W"
			}
			if err := b.FuseWriteChunk(targetPath, mode, uint32(offset), data[offset:end]); err != nil {
				return targetPath, err
			}
		}
	}

	if err := b.FuseCommit(targetPath); err != nil {
		return targetPath, err
	}
	return targetPath, nil
}

// findActiveLakatosFuseMount checks /proc/mounts for a live fuse.lakatos mount
// (created by a running `lakat tether` process) and verifies it is responsive.
func findActiveLakatosFuseMount() string {
	mounts, err := os.ReadFile("/proc/mounts")
	if err != nil {
		return ""
	}
	for _, line := range strings.Split(string(mounts), "\n") {
		fields := strings.Fields(line)
		if len(fields) >= 3 && fields[2] == "fuse.lakatos" {
			mp := fields[1]
			if st, err := os.Stat(filepath.Join(mp, "flash")); err == nil && st.IsDir() {
				return mp
			}
		}
	}
	return ""
}

func pushViaFuseMount(mountPoint, srcBaseName string, data []byte, vfsDest string) (string, error) {
	cleaned, trailingSlash, err := normalizeVfsDest(vfsDest)
	if err != nil {
		return "", err
	}

	targetPath := cleaned
	hostPath := filepath.Join(mountPoint, strings.TrimPrefix(targetPath, "/"))
	if trailingSlash || strings.Contains(srcBaseName, "/") ||
		cleaned == "/flash" || cleaned == "/sd" || cleaned == "/net" {
		targetPath = path.Join(cleaned, srcBaseName)
		hostPath = filepath.Join(mountPoint, strings.TrimPrefix(targetPath, "/"))
	} else if st, err := os.Stat(hostPath); err == nil && st.IsDir() {
		targetPath = path.Join(cleaned, srcBaseName)
		hostPath = filepath.Join(mountPoint, strings.TrimPrefix(targetPath, "/"))
	}

	parentDir := path.Dir(targetPath)
	if parentDir != "/flash" && parentDir != "/sd" && parentDir != "/net" && parentDir != "/" && parentDir != "." {
		_ = os.MkdirAll(filepath.Dir(hostPath), 0o755)
	}

	if err := os.WriteFile(hostPath, data, 0o644); err != nil {
		return targetPath, err
	}
	return targetPath, nil
}

type pushItem struct {
	srcPath string
	srcBase string
	data    []byte
}

func shouldSkipPushDirEntry(name string) bool {
	return strings.HasPrefix(name, ".") || strings.HasSuffix(name, "~")
}

func collectPushItems(srcPaths []string) ([]pushItem, bool, error) {
	var items []pushItem
	hasDir := false
	for _, rawSrc := range srcPaths {
		hasTrailingSep := strings.HasSuffix(rawSrc, "/") || strings.HasSuffix(rawSrc, string(os.PathSeparator))
		st, err := os.Stat(rawSrc)
		if err != nil {
			return nil, false, err
		}
		if !st.IsDir() {
			data, err := os.ReadFile(rawSrc)
			if err != nil {
				return nil, false, err
			}
			items = append(items, pushItem{
				srcPath: rawSrc,
				srcBase: filepath.Base(rawSrc),
				data:    data,
			})
			continue
		}

		hasDir = true
		cleanRoot := filepath.Clean(rawSrc)
		prefixDir := ""
		if len(srcPaths) > 1 && !hasTrailingSep {
			prefixDir = filepath.Base(cleanRoot)
		}
		walkErr := filepath.Walk(cleanRoot, func(curPath string, info os.FileInfo, werr error) error {
			if werr != nil {
				return werr
			}
			if curPath == cleanRoot {
				return nil
			}
			name := info.Name()
			if shouldSkipPushDirEntry(name) {
				if info.IsDir() {
					return filepath.SkipDir
				}
				return nil
			}
			if info.IsDir() {
				return nil
			}
			rel, err := filepath.Rel(cleanRoot, curPath)
			if err != nil {
				return err
			}
			relSlash := filepath.ToSlash(rel)
			if prefixDir != "" {
				relSlash = path.Join(prefixDir, relSlash)
			}
			data, err := os.ReadFile(curPath)
			if err != nil {
				return err
			}
			items = append(items, pushItem{
				srcPath: curPath,
				srcBase: relSlash,
				data:    data,
			})
			return nil
		})
		if walkErr != nil {
			return nil, false, walkErr
		}
	}
	return items, hasDir, nil
}

func cmdPush(args []string) {
	fs := flag.NewFlagSet("push", flag.ExitOnError)
	wire := fs.String("wire", "/dev/ttyUSB0", "Serial device connected to CYD (e.g. /dev/ttyUSB0 or /dev/ttyACM0)")
	baud := fs.Uint("baud", 921600, "Serial baud rate")
	quiet := fs.Bool("q", false, "Suppress output on success")
	fs.Usage = func() {
		fmt.Fprintf(os.Stderr, "Usage: lakat push [-wire /dev/ttyUSB0] [-baud 921600] [-q] SRC_PATH... VFS_DEST\n\n")
		fmt.Fprintf(os.Stderr, "Uploads one or more files or directory trees from the Linux PC to VFS_DEST\n")
		fmt.Fprintf(os.Stderr, "(/flash/..., /sd/..., or /net/...) in the Lakatos VFS.\n\n")
		fs.PrintDefaults()
	}
	fs.Parse(args)

	if fs.NArg() < 2 {
		fs.Usage()
		os.Exit(2)
	}

	srcPaths := fs.Args()[:fs.NArg()-1]
	vfsDest := fs.Arg(fs.NArg() - 1)
	items, hasDir, err := collectPushItems(srcPaths)
	if err != nil {
		fmt.Fprintf(os.Stderr, "lakat push: %v\n", err)
		os.Exit(1)
	}
	if (len(srcPaths) > 1 || hasDir) && !strings.HasSuffix(vfsDest, "/") &&
		vfsDest != "/flash" && vfsDest != "/sd" && vfsDest != "/net" {
		vfsDest += "/"
	}

	// If a live `lakat tether` FUSE mount is active, write through it so we do
	// not contend for the open serial port.
	if mp := findActiveLakatosFuseMount(); mp != "" {
		allOk := true
		for _, it := range items {
			targetPath, err := pushViaFuseMount(mp, it.srcBase, it.data, vfsDest)
			if err != nil {
				allOk = false
				break
			}
			if !*quiet {
				fmt.Printf("Pushed %s (%d bytes) -> %s (via %s)\n", it.srcPath, len(it.data), targetPath, mp)
			}
		}
		if allOk {
			return
		}
	}

	options := OpenSerialOptions{
		PortName:        *wire,
		BaudRate:        *baud,
		DataBits:        8,
		StopBits:        1,
		MinimumReadSize: 1,
	}

	port, err := OpenSerial(options)
	if err != nil {
		fmt.Fprintf(os.Stderr, "lakat push: cannot open %s: %v\n", options.PortName, err)
		os.Exit(1)
	}
	defer port.Close()

	bridge := NewTetherBridge()
	bridge.SetPort(port)
	go bridge.ReadPortLoop(port, nil)

	_ = bridge.WriteLine("\x03")
	if err := bridge.WaitUntilReady(vfsDest, 15*time.Second); err != nil {
		fmt.Fprintf(os.Stderr, "lakat push: %v\n", err)
		os.Exit(1)
	}

	bridge.FusePushBegin()
	defer bridge.FusePushEnd()

	madeDirs := make(map[string]bool)
	for _, it := range items {
		targetPath, err := bridge.pushBytesWithCache(it.srcBase, it.data, vfsDest, madeDirs)
		if err != nil {
			bridge.FusePushEnd()
			fmt.Fprintf(os.Stderr, "lakat push %s -> %s failed: %v\n", it.srcPath, targetPath, err)
			os.Exit(1)
		}
		if !*quiet {
			fmt.Printf("Pushed %s (%d bytes) -> %s\n", it.srcPath, len(it.data), targetPath)
		}
	}
	bridge.FusePushEnd()
	os.Exit(0)
}

func cmdTether(args []string) {
	fs := flag.NewFlagSet("tether", flag.ExitOnError)
	wire := fs.String("wire", "/dev/ttyUSB0", "Serial device connected to CYD (e.g. /dev/ttyUSB0 or /dev/ttyACM0)")
	baud := fs.Uint("baud", 921600, "Serial baud rate")
	mount := fs.String("mount", "/tmp/lakatos", "Linux FUSE mountpoint for /flash, /sd, and /net (empty to disable)")
	pcDir := fs.String("pc", "", "Local PC directory to serve as /net over USB when CYD has '/net to PC' enabled")
	reconnect := fs.Bool("reconnect", false, "Reconnect if the USB serial connection drops")
	drain := fs.Duration("drain", 0, "If > 0, exit this duration after stdin reaches EOF (0 = keep streaming logs)")
	fs.Parse(args)

	options := OpenSerialOptions{
		PortName:        *wire,
		BaudRate:        *baud,
		DataBits:        8,
		StopBits:        1,
		MinimumReadSize: 1,
	}

	bridge := NewTetherBridge()
	if *pcDir != "" {
		absPc, err := filepath.Abs(*pcDir)
		if err != nil {
			fmt.Fprintf(os.Stderr, "lakat tether: invalid -pc directory %q: %v\n", *pcDir, err)
			os.Exit(1)
		}
		fi, err := os.Stat(absPc)
		if err != nil || !fi.IsDir() {
			fmt.Fprintf(os.Stderr, "lakat tether: -pc directory %q does not exist or is not a directory\n", absPc)
			os.Exit(1)
		}
		bridge.SetPcNetDir(absPc)
		fmt.Fprintf(os.Stderr, "[tether serving /net from PC dir: %s]\n", absPc)
	}
	var cleanupMu sync.Mutex
	cleanupFuse := func() {}
	runCleanup := func() {
		// Note: Do NOT call activePort.Close() here before os.Exit(0); the serial
		// *os.File is in blocking mode (SetNonblock(false)), so Go's internal/poll
		// fdMutex makes Close() block until ReadPortLoop's blocking Read() returns.
		bridge.SetPort(nil)
		cleanupMu.Lock()
		cf := cleanupFuse
		cleanupMu.Unlock()
		cf()
	}

	sigCh := make(chan os.Signal, 2)
	signal.Notify(sigCh, os.Interrupt, syscall.SIGTERM)
	go func() {
		<-sigCh
		runCleanup()
		fmt.Fprintln(os.Stderr, "\n[tether exiting]")
		os.Exit(0)
	}()

	var fuseStarted sync.Once
	maybeStartFuse := func() {
		fuseStarted.Do(func() {
			if *mount == "" {
				return
			}
			cf, err := startTetherFuse(*mount, bridge)
			if err != nil {
				fmt.Fprintf(os.Stderr, "[tether FUSE warning: %v]\n", err)
				return
			}
			cleanupMu.Lock()
			cleanupFuse = cf
			cleanupMu.Unlock()
			fmt.Fprintf(os.Stderr, "[tether FUSE mounted at %s/{flash,sd,net}]\n", *mount)
		})
	}

	// Goroutine to read cooked lines from stdin and send them to the CYD
	go func() {
		for {
			bridge.portMu.Lock()
			ready := bridge.activePort != nil
			bridge.portMu.Unlock()
			if ready {
				break
			}
			time.Sleep(20 * time.Millisecond)
		}

		stdinIsTerm := false
		if fi, err := os.Stdin.Stat(); err == nil && (fi.Mode()&os.ModeCharDevice) != 0 {
			stdinIsTerm = true
		}

		if len(fs.Args()) > 0 || !stdinIsTerm {
			_ = bridge.WaitUntilReady("/flash", 15*time.Second)
		}

		// Send any positional arguments as initial commands
		if len(fs.Args()) > 0 {
			initCmds := fs.Args()
			if len(initCmds) > 1 {
				switch strings.ToLower(initCmds[0]) {
				case "netpass", "shpass", "netpc", "run", "preview", "cp", "ls", "dev", "spot", "wifi", "devname", "serial", "neturl", "airport":
					initCmds = []string{strings.Join(initCmds, " ")}
				}
			}
			for _, initCmd := range initCmds {
				if strings.EqualFold(strings.TrimSpace(initCmd), "bye") {
					runCleanup()
					fmt.Fprintln(os.Stderr, "[tether exiting]")
					os.Exit(0)
				}
				_ = bridge.WriteLine(initCmd)
				time.Sleep(150 * time.Millisecond)
			}
		}

		// If positional commands were supplied with -drain and stdin is a terminal,
		// drain and exit without waiting for interactive stdin EOF.
		if len(fs.Args()) > 0 && *drain > 0 && stdinIsTerm {
			time.Sleep(*drain)
			runCleanup()
			os.Exit(0)
		}

		reader := bufio.NewReader(os.Stdin)
		for {
			line, err := reader.ReadString('\n')
			if len(line) > 0 {
				trimmed := strings.TrimSpace(line)
				if trimmed == "" || strings.HasPrefix(trimmed, "#") {
					if err != nil {
						if *drain > 0 {
							time.Sleep(*drain)
							runCleanup()
							os.Exit(0)
						}
						return
					}
					continue
				}
				if strings.EqualFold(trimmed, "bye") {
					runCleanup()
					fmt.Fprintln(os.Stderr, "[tether exiting]")
					os.Exit(0)
				}
				if strings.EqualFold(trimmed, "exit") || strings.EqualFold(trimmed, "quit") {
					fmt.Fprintln(os.Stderr, "[tether: type 'bye' (or press ^C) to shut down lakat tether]")
					continue
				}
				if werr := bridge.WriteLine(trimmed); werr != nil {
					fmt.Fprintf(os.Stderr, "[tether write error: %v]\n", werr)
				} else if !stdinIsTerm {
					time.Sleep(200 * time.Millisecond)
				}
			}
			if err != nil {
				if *drain > 0 {
					time.Sleep(*drain)
					runCleanup()
					os.Exit(0)
				}
				return
			}
		}
	}()

	for {
		port, err := OpenSerial(options)
		if err != nil {
			if !*reconnect {
				fmt.Fprintf(os.Stderr, "lakat tether: cannot open %s: %v\n", options.PortName, err)
				os.Exit(1)
			}
			time.Sleep(300 * time.Millisecond)
			continue
		}

		bridge.SetPort(port)
		fmt.Fprintf(os.Stderr, "[tether connected to %s @ %d baud]\n", options.PortName, options.BaudRate)
		maybeStartFuse()

		bridge.ReadPortLoop(port, os.Stdout)

		bridge.SetPort(nil)
		_ = port.Close()

		if !*reconnect {
			runCleanup()
			fmt.Fprintln(os.Stderr, "\n[tether disconnected]")
			return
		}
		fmt.Fprintln(os.Stderr, "\n[tether disconnected; waiting to reconnect...]")
		time.Sleep(300 * time.Millisecond)
	}
}
