using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.ComTypes;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;
using System.Web.Script.Serialization;

namespace NandMtpPull
{
    public sealed class PartEntry
    {
        public uint id;
        public string name;
        public string alias;
        public string filename;
        public string kind;
        public bool openable;
        public string open_rc;
        public ulong size;
        public bool fs_mounted;
        public string fs_rc;
        public int fs_files;
        public int fs_dirs;
        public ulong fs_bytes;
    }

    public sealed class PartManifest
    {
        public string app;
        public string version;
        public string serial;
        public uint max_chunk_size;
        public ulong part_slice_size;
        public List<PartEntry> partitions;
    }

    internal sealed class ZstdStreamVerifier : IDisposable
    {
        [DllImport("libzstd.dll", CallingConvention = CallingConvention.Cdecl)]
        private static extern IntPtr ZSTD_createDCtx();

        [DllImport("libzstd.dll", CallingConvention = CallingConvention.Cdecl)]
        private static extern UIntPtr ZSTD_freeDCtx(IntPtr dctx);

        [DllImport("libzstd.dll", CallingConvention = CallingConvention.Cdecl)]
        private static extern UIntPtr ZSTD_decompressDCtx(IntPtr dctx, IntPtr dst, UIntPtr dstCapacity, IntPtr src, UIntPtr srcSize);

        [DllImport("libzstd.dll", CallingConvention = CallingConvention.Cdecl)]
        private static extern uint ZSTD_isError(UIntPtr code);

        [DllImport("libzstd.dll", CallingConvention = CallingConvention.Cdecl)]
        private static extern uint ZSTD_versionNumber();

        [DllImport("libzstd.dll", CallingConvention = CallingConvention.Cdecl)]
        private static extern IntPtr ZSTD_getErrorName(UIntPtr code);

        [DllImport("libzstd.dll", CallingConvention = CallingConvention.Cdecl)]
        private static extern ulong ZSTD_getFrameContentSize(IntPtr src, UIntPtr srcSize);

        private readonly string _zstdExe;
        private IntPtr _dctx;
        private byte[] _outBuf = new byte[1024 * 1024];

        public bool UsingNativeDll { get { return _dctx != IntPtr.Zero; } }

        public ZstdStreamVerifier(string zstdExe)
        {
            _zstdExe = zstdExe;
            try
            {
                _dctx = ZSTD_createDCtx();
            }
            catch (DllNotFoundException)
            {
                _dctx = IntPtr.Zero;
            }
            catch (BadImageFormatException)
            {
                _dctx = IntPtr.Zero;
            }
        }

        public byte[] VerifyFrame(byte[] payload, int payloadOff, int payloadLen, int rawLen)
        {
            if (_dctx != IntPtr.Zero)
            {
                if (_outBuf.Length < rawLen) _outBuf = new byte[rawLen];
                var hSrc = GCHandle.Alloc(payload, GCHandleType.Pinned);
                var hDst = GCHandle.Alloc(_outBuf, GCHandleType.Pinned);
                UIntPtr rc;
                ulong fcs = 0;
                try
                {
                    IntPtr srcPtr = IntPtr.Add(hSrc.AddrOfPinnedObject(), payloadOff);
                    fcs = ZSTD_getFrameContentSize(srcPtr, (UIntPtr)payloadLen);
                    rc = ZSTD_decompressDCtx(_dctx, hDst.AddrOfPinnedObject(), (UIntPtr)rawLen, srcPtr, (UIntPtr)payloadLen);
                }
                finally
                {
                    hDst.Free();
                    hSrc.Free();
                }
                if (ZSTD_isError(rc) != 0)
                {
                    string errName = Marshal.PtrToStringAnsi(ZSTD_getErrorName(rc)) ?? "?";
                    uint zver = ZSTD_versionNumber();
                    int hexLen = Math.Min(16, payloadLen);
                    var hsb = new StringBuilder(hexLen * 3);
                    for (int hi = 0; hi < hexLen; hi++) hsb.AppendFormat("{0:X2} ", payload[payloadOff + hi]);
                    throw new InvalidDataException(string.Format(
                        "libzstd ZSTD_decompressDCtx error code={0} ({1}) libver={2} off={3} payLen={4} rawLen={5} fcs={6} head=[{7}]",
                        rc.ToUInt64(), errName, zver, payloadOff, payloadLen, rawLen, fcs, hsb.ToString().Trim()));
                }
                if ((long)rc.ToUInt64() != rawLen)
                    throw new InvalidDataException("libzstd decompressed size mismatch got=" + rc.ToUInt64() + " expected=" + rawLen);
                using (var sha = SHA256.Create())
                    return sha.ComputeHash(_outBuf, 0, rawLen);
            }

            // Safe one-shot per-frame zstd.exe fallback (closes stdin per frame so v1.5.7 never deadlocks on pipe buffering).
            var psi = new ProcessStartInfo
            {
                FileName = _zstdExe,
                Arguments = "-q -d -c",
                UseShellExecute = false,
                RedirectStandardInput = true,
                RedirectStandardOutput = true,
                RedirectStandardError = true,
                CreateNoWindow = true
            };
            using (var proc = Process.Start(psi))
            {
                Exception writeEx = null;
                var writer = Task.Run(() =>
                {
                    try
                    {
                        proc.StandardInput.BaseStream.Write(payload, payloadOff, payloadLen);
                        proc.StandardInput.BaseStream.Close();
                    }
                    catch (Exception ex) { writeEx = ex; }
                });
                var errTask = Task.Run(() => proc.StandardError.ReadToEnd());

                using (var sha = SHA256.Create())
                {
                    int rem = rawLen;
                    while (rem > 0)
                    {
                        int ask = Math.Min(rem, _outBuf.Length);
                        int got = proc.StandardOutput.BaseStream.Read(_outBuf, 0, ask);
                        if (got <= 0) break;
                        sha.TransformBlock(_outBuf, 0, got, null, 0);
                        rem -= got;
                    }
                    sha.TransformFinalBlock(new byte[0], 0, 0);
                    writer.Wait();
                    string errTxt = errTask.Result;
                    proc.WaitForExit();
                    if (writeEx != null) throw writeEx;
                    if (proc.ExitCode != 0 || rem != 0)
                        throw new InvalidDataException("zstd -q -d -c failed rc=" + proc.ExitCode + " rem=" + rem + " err=" + errTxt);
                    return sha.Hash;
                }
            }
        }

        public void Dispose()
        {
            if (_dctx != IntPtr.Zero)
            {
                try { ZSTD_freeDCtx(_dctx); } catch { }
                _dctx = IntPtr.Zero;
            }
        }
    }

    internal static class Program
    {
        private const ushort OP_NAND_LIST = 0x9901;
        private const ushort OP_NAND_READ_CHUNK = 0x9902;
        private const uint NMTP_MAGIC = 0x50544D4Eu;
        private const uint NMTP_HDR_ZSTD = 1u << 0;
        private const uint NMTP_HDR_ALL_ZERO = 1u << 1;
        private const uint NMTP_REQ_COMPRESS_ZSTD = 1u << 0;
        private const uint NMTP_REQ_ZERO_SKIP = 1u << 1;

        private static string FindZstd()
        {
            string baseDir = AppDomain.CurrentDomain.BaseDirectory ?? "";
            string[] cands = {
                Path.Combine(baseDir, "zstd.exe"),
                "zstd.exe"
            };
            foreach (var c in cands)
            {
                if (!string.IsNullOrEmpty(c) && File.Exists(c)) return c;
            }
            string pathEnv = Environment.GetEnvironmentVariable("PATH") ?? "";
            foreach (var dir in pathEnv.Split(';'))
            {
                if (string.IsNullOrEmpty(dir)) continue;
                string p = Path.Combine(dir, "zstd.exe");
                if (File.Exists(p)) return p;
            }
            return null;
        }

        private static string Hex(byte[] b)
        {
            var sb = new StringBuilder(b.Length * 2);
            foreach (var x in b) sb.AppendFormat("{0:x2}", x);
            return sb.ToString();
        }

        private static bool BytesEqual(byte[] a, byte[] b, int offB, int len)
        {
            for (int i = 0; i < len; i++)
                if (a[i] != b[offB + i]) return false;
            return true;
        }

        private static string FmtSize(ulong bytes)
        {
            string[] u = { "B", "KiB", "MiB", "GiB", "TiB" };
            double v = bytes;
            int idx = 0;
            while (v >= 1024.0 && idx < u.Length - 1) { v /= 1024.0; idx++; }
            return idx == 0 ? bytes + " B" : string.Format("{0:F2} {1}", v, u[idx]);
        }

        private static int ScoreDevice(WpdDeviceInfo d, string filter, string pinnedId)
        {
            if (!string.IsNullOrEmpty(pinnedId) && string.Equals(d.Id, pinnedId, StringComparison.OrdinalIgnoreCase))
                return 10000;
            string hay = (d.Id + " " + d.Name + " " + d.Description + " " + d.Manufacturer).ToLowerInvariant();
            if (!string.IsNullOrEmpty(filter))
                return hay.Contains(filter.ToLowerInvariant()) ? 5000 : -1;

            int score = 0;
            string idLow = (d.Id ?? "").ToLowerInvariant();
            string nameLow = (d.Name ?? "").ToLowerInvariant();
            string descLow = (d.Description ?? "").ToLowerInvariant();
            if (idLow.Contains("haj")) score += 100;
            if (nameLow.Contains("switch 2") || descLow.Contains("switch 2")) score += 80;
            if (nameLow.Contains("nintendo switch") || descLow.Contains("nintendo switch")) score += 40;
            if (hay.Contains("nand")) score += 30;
            if (hay.Contains("vid_057e")) score += 20;
            if (hay.Contains("switch")) score += 10;
            return score > 0 ? score : -1;
        }

        private static WpdDeviceInfo PickDevice(List<WpdDeviceInfo> devs, string filter, string pinnedId)
        {
            WpdDeviceInfo best = null;
            int bestScore = -1;
            foreach (var d in devs)
            {
                int sc = ScoreDevice(d, filter, pinnedId);
                if (sc > bestScore) { bestScore = sc; best = d; }
            }
            return best;
        }

        private static WpdSession OpenSwitch(string filter)
        {
            var devs = WpdSession.EnumerateDevices();
            if (devs.Count == 0)
            {
                Console.Error.WriteLine("No WPD devices found. Please connect Switch 2 via USB and launch nand-mtp.nro.");
                return null;
            }
            WpdDeviceInfo chosen = PickDevice(devs, filter, null);
            if (chosen == null)
            {
                Console.Error.WriteLine("Switch 2 MTP device not found. Detected WPD devices:");
                foreach (var d in devs) Console.Error.WriteLine("  - " + d.Name + " | " + d.Description + " | " + d.Id);
                return null;
            }
            Console.WriteLine("Connecting WPD: {0} ({1})", chosen.Name, chosen.Description);
            Console.Out.Flush();
            return WpdSession.Open(chosen);
        }

        private static WpdSession ReopenPinned(string pinnedDeviceId, string fallbackFilter, int timeoutMs)
        {
            var sw = Stopwatch.StartNew();
            while (sw.ElapsedMilliseconds < timeoutMs)
            {
                try
                {
                    var devs = WpdSession.EnumerateDevices();
                    WpdDeviceInfo chosen = PickDevice(devs, fallbackFilter, pinnedDeviceId);
                    if (chosen != null)
                    {
                        WpdSession cand = null;
                        try
                        {
                            cand = WpdSession.Open(chosen);
                            string err;
                            if (TryVendorList(cand, out err) != null)
                            {
                                Console.Error.WriteLine("[REOPEN] Connected: {0} ({1})", chosen.Name, chosen.Id);
                                return cand;
                            }
                            cand.Dispose();
                        }
                        catch
                        {
                            if (cand != null) { try { cand.Dispose(); } catch { } }
                        }
                    }
                }
                catch { }
                Thread.Sleep(500);
            }
            return null;
        }

        private static PartManifest TryVendorList(WpdSession s, out string err)
        {
            err = null;
            try
            {
                ushort rc;
                byte[] jsonBytes = s.MtpReadCommand(OP_NAND_LIST, null, out rc);
                if (rc != 0x2001)
                {
                    err = "MTP response 0x" + rc.ToString("X4");
                    return null;
                }
                string json = Encoding.UTF8.GetString(jsonBytes).TrimEnd('\0');
                var ser = new JavaScriptSerializer { MaxJsonLength = int.MaxValue };
                return ser.Deserialize<PartManifest>(json);
            }
            catch (Exception ex)
            {
                err = ex.Message + " (HR=0x" + (ex.HResult & 0xFFFFFFFFL).ToString("X8") + ")";
                return null;
            }
        }

        private static byte[] CompressBufferToZstdFrame(string zstdExe, byte[] data, int off, int len, int level)
        {
            // Used only for raw-fallback chunks (incompressible high-entropy) so output .zst stays a pure Zstd stream.
            // Store using level 1 (fast) or --no-check? Keep checksum enabled for integrity!
            int lvl = level < 0 ? 1 : level;
            var psi = new ProcessStartInfo
            {
                FileName = zstdExe,
                Arguments = string.Format("-q -c -{0} --check", lvl),
                UseShellExecute = false,
                RedirectStandardInput = true,
                RedirectStandardOutput = true,
                RedirectStandardError = true,
                CreateNoWindow = true
            };
            using (var p = Process.Start(psi))
            using (var ms = new MemoryStream())
            {
                var reader = Task.Run(() => p.StandardOutput.BaseStream.CopyTo(ms));
                p.StandardInput.BaseStream.Write(data, off, len);
                p.StandardInput.BaseStream.Close();
                reader.Wait();
                p.WaitForExit();
                if (p.ExitCode != 0) throw new InvalidOperationException("zstd compress failed rc=" + p.ExitCode);
                return ms.ToArray();
            }
        }

        private static byte[] WrapRawAsUncompressedZstdFrame(byte[] data, int off, int len)
        {
            // Pure C# RFC 8878 Zstd RAW-block frame (zero CPU overhead, valid in ANY zstd decoder!).
            // Format: Magic(4) + FHD(1, single-segment + FCS=4) + FCS(4) + [block_hdr(3) + raw_bytes]...
            const int MAX_BLOCK = 128 * 1024;
            int numBlocks = (len + MAX_BLOCK - 1) / MAX_BLOCK;
            if (numBlocks == 0) numBlocks = 1;
            using (var ms = new MemoryStream(len + 16 + numBlocks * 3))
            using (var bw = new BinaryWriter(ms))
            {
                bw.Write(0xFD2FB528u);        // Zstd frame magic
                bw.Write((byte)0xA0);         // FHD: FCS_Field_Size=4 bytes (bits 7-6=10), Single_Segment_flag=1 (bit 5=1)
                bw.Write((uint)len);          // Frame_Content_Size
                int pos = 0;
                do
                {
                    int take = Math.Min(MAX_BLOCK, len - pos);
                    bool last = (pos + take) == len;
                    uint bh = (last ? 1u : 0u) | (0u << 1) | ((uint)take << 3); // Block_Type=0 (Raw_Block)
                    bw.Write((byte)(bh & 0xFF));
                    bw.Write((byte)((bh >> 8) & 0xFF));
                    bw.Write((byte)((bh >> 16) & 0xFF));
                    if (take > 0) bw.Write(data, off + pos, take);
                    pos += take;
                } while (pos < len);
                return ms.ToArray();
            }
        }

        private static byte[] MakeZeroSha256(int rawLen)
        {
            byte[] z = new byte[65536];
            using (var sha = SHA256.Create())
            {
                int rem = rawLen;
                while (rem > 0)
                {
                    int step = Math.Min(rem, z.Length);
                    sha.TransformBlock(z, 0, step, null, 0);
                    rem -= step;
                }
                sha.TransformFinalBlock(new byte[0], 0, 0);
                return sha.Hash;
            }
        }

        private static int CmdList(string deviceFilter, string mode)
        {
            using (var s = OpenSwitch(deviceFilter))
            {
                if (s == null) return 1;
                string err = "forced standard mode";
                var m = (mode == "standard") ? null : TryVendorList(s, out err);
                if (m != null)
                {
                    Console.WriteLine("Fast vendor mode available (0x9901 OK) | Serial: {0} | MaxChunk: {1}", m.serial, FmtSize(m.max_chunk_size));
                    foreach (var p in m.partitions)
                    {
                        if (p.kind == "fs")
                            Console.WriteLine("  {0,2}  {1,-32}  FS     mounted={2} files={3} ({4})", p.id, p.name, p.fs_mounted, p.fs_files, FmtSize(p.fs_bytes));
                        else if (p.openable)
                            Console.WriteLine("  {0,2}  {1,-32}  RAW    {2,14} ({3})", p.id, p.name, p.size, FmtSize(p.size));
                        else
                            Console.WriteLine("  {0,2}  {1,-32}  LOCKED {2}", p.id, p.name, p.open_rc);
                    }
                    Console.Out.Flush();
                    return 0;
                }
                Console.WriteLine("Standard MTP listing ({0}):", err);
                foreach (var st in s.ListChildren("DEVICE"))
                {
                    Console.WriteLine("Storage: {0} ({1})", st.Name, st.Id);
                    foreach (var ch in s.ListChildren(st.Id))
                    {
                        Console.WriteLine("  {0,-40} {1,14} {2}", ch.Name, ch.IsFolder ? "<DIR>" : FmtSize(ch.Size), ch.IsFolder ? "" : ch.Size.ToString());
                    }
                }
                Console.Out.Flush();
                return 0;
            }
        }

        private static bool LoadResumeState(string zstPath, ulong maxPartSize, out ulong startOffset, out ulong zstOffset, out long chunkCount)
        {
            startOffset = 0;
            zstOffset = 0;
            chunkCount = 0;
            string resumePath = zstPath + ".resume";
            string chunksPath = zstPath + ".chunks";
            if (!File.Exists(resumePath) || !File.Exists(zstPath)) return false;

            var lines = File.ReadAllLines(resumePath);
            if (lines.Length < 2) return false;

            ulong ro, zo;
            if (!ulong.TryParse(lines[0].Trim(), out ro) || !ulong.TryParse(lines[1].Trim(), out zo))
                return false;
            var fi = new FileInfo(zstPath);
            if (ro > maxPartSize || (ulong)fi.Length < zo) return false;

            // Legacy multi-line .resume format (lines 2..end contain chunk SHA-256 records).
            if (lines.Length > 3)
            {
                var migrated = new List<string>(lines.Length - 2);
                for (int i = 2; i < lines.Length; i++)
                    if (!string.IsNullOrWhiteSpace(lines[i])) migrated.Add(lines[i].Trim());
                string tmpChunks = chunksPath + ".tmp";
                File.WriteAllLines(tmpChunks, migrated.ToArray());
                if (File.Exists(chunksPath)) File.Delete(chunksPath);
                File.Move(tmpChunks, chunksPath);

                startOffset = ro;
                zstOffset = zo;
                chunkCount = migrated.Count;
                string tmpRes = resumePath + ".tmp";
                File.WriteAllText(tmpRes, ro + "\n" + zo + "\n" + chunkCount + "\n");
                File.Delete(resumePath);
                File.Move(tmpRes, resumePath);
                return true;
            }

            // New compact 3-line .resume + append-only .chunks format.
            if (!File.Exists(chunksPath)) return false;
            long expected = -1;
            if (lines.Length >= 3)
            {
                long parsed;
                if (long.TryParse(lines[2].Trim(), out parsed) && parsed >= 0) expected = parsed;
            }
            long actual = 0;
            using (var sr = new StreamReader(chunksPath))
            {
                string ln;
                while ((ln = sr.ReadLine()) != null)
                    if (!string.IsNullOrWhiteSpace(ln)) actual++;
            }
            if (expected >= 0 && actual > expected)
            {
                // Truncate uncheckpointed trailing lines from a previous interrupted flush.
                string tmpChunks = chunksPath + ".tmp";
                long kept = 0;
                using (var sr = new StreamReader(chunksPath))
                using (var sw = new StreamWriter(tmpChunks, false, Encoding.UTF8))
                {
                    string ln;
                    while (kept < expected && (ln = sr.ReadLine()) != null)
                    {
                        if (!string.IsNullOrWhiteSpace(ln)) { sw.WriteLine(ln.Trim()); kept++; }
                    }
                }
                File.Delete(chunksPath);
                File.Move(tmpChunks, chunksPath);
                actual = kept;
            }
            else if (expected >= 0 && actual < expected)
            {
                return false;
            }

            startOffset = ro;
            zstOffset = zo;
            chunkCount = actual;
            return true;
        }

        private static void FlushResumeCheckpoint(string chunksPath, string resumePath, ulong off, ulong zstOffset, ref long totalChunks, List<string> pending)
        {
            if (pending.Count > 0)
            {
                File.AppendAllLines(chunksPath, pending.ToArray());
                totalChunks += pending.Count;
                pending.Clear();
            }
            string tmpRes = resumePath + ".tmp";
            File.WriteAllText(tmpRes, off + "\n" + zstOffset + "\n" + totalChunks + "\n");
            if (File.Exists(resumePath)) File.Delete(resumePath);
            File.Move(tmpRes, resumePath);
        }

        private static void FinalizeSha256FromChunks(PartEntry p, string zstPath, string chunksPath, string resumePath, string shaPath, ulong zstOffset, long totalChunks)
        {
            string tmpSha = shaPath + ".tmp";
            using (var sw = new StreamWriter(tmpSha, false, Encoding.UTF8))
            {
                sw.WriteLine("# nand-mtp fast-mode verified backup");
                sw.WriteLine("# partition_id=" + p.id + " name=" + p.name + " raw_size=" + p.size + " zst_size=" + zstOffset);
                sw.WriteLine("# zst_file=" + Path.GetFileName(zstPath));
                sw.WriteLine("# chunks=" + totalChunks);
                if (File.Exists(chunksPath))
                {
                    using (var sr = new StreamReader(chunksPath))
                    {
                        string ln;
                        while ((ln = sr.ReadLine()) != null)
                            if (!string.IsNullOrWhiteSpace(ln)) sw.WriteLine(ln.Trim());
                    }
                }
            }
            if (File.Exists(shaPath)) File.Delete(shaPath);
            File.Move(tmpSha, shaPath);
            if (File.Exists(resumePath)) File.Delete(resumePath);
            if (File.Exists(chunksPath)) File.Delete(chunksPath);
        }

        private static void PullPartitionFast(ref WpdSession s, string deviceFilter, string zstdExe, PartEntry p, string outDir, uint chunkBytes, int zstdLevel, bool resume, ulong maxBytesOverride)
        {
            Directory.CreateDirectory(outDir);
            string zstPath = Path.Combine(outDir, p.filename + ".zst");
            string shaPath = Path.Combine(outDir, p.filename + ".sha256");
            string resumePath = zstPath + ".resume";
            string chunksPath = zstPath + ".chunks";
            string pinnedDeviceId = (s != null && s.Info != null) ? s.Info.Id : null;

            ulong targetSize = maxBytesOverride > 0 ? Math.Min(maxBytesOverride, p.size) : p.size;
            ulong startOffset = 0;
            ulong zstOffset = 0;
            long totalChunks = 0;
            var pendingDigests = new List<string>(32);

            if (resume && maxBytesOverride == 0)
            {
                if (LoadResumeState(zstPath, p.size, out startOffset, out zstOffset, out totalChunks))
                {
                    Console.WriteLine("[RESUME] {0} from raw={1} zst={2} chunks={3}", p.filename, FmtSize(startOffset), FmtSize(zstOffset), totalChunks);
                }
            }
            else if (maxBytesOverride == 0 && File.Exists(chunksPath))
            {
                File.Delete(chunksPath);
            }

            if (startOffset >= targetSize && maxBytesOverride == 0)
            {
                Console.WriteLine("[SKIP] {0} already complete ({1})", p.filename, FmtSize(p.size));
                return;
            }

            var zeroShaCache = new Dictionary<int, byte[]>();
            var verifiedZeroFrameCache = new Dictionary<int, byte[]>();
            var sw = Stopwatch.StartNew();
            ulong rawDone = 0;
            ulong wireDone = 0;
            ulong zeroDone = 0;
            uint flags = NMTP_REQ_COMPRESS_ZSTD | NMTP_REQ_ZERO_SKIP | (((uint)(sbyte)zstdLevel & 0xFF) << 8);
            double lastPrint = 0;

            using (var verifier = new ZstdStreamVerifier(zstdExe))
            using (var fs = new FileStream(zstPath, startOffset == 0 ? FileMode.Create : FileMode.Open, FileAccess.ReadWrite, FileShare.Read, 4 * 1024 * 1024))
            {
                fs.SetLength((long)zstOffset);
                fs.Seek((long)zstOffset, SeekOrigin.Begin);

                ulong off = startOffset;
                while (off < targetSize)
                {
                    uint ask = (uint)Math.Min((ulong)chunkBytes, targetSize - off);
                    uint[] prms = { p.id, (uint)(off & 0xFFFFFFFF), (uint)(off >> 32), ask, flags };

                    byte[] pkt = null;
                    ushort rc = 0;
                    Exception lastEx = null;
                    const int maxAttempts = 6;
                    for (int attempt = 0; attempt < maxAttempts; attempt++)
                    {
                        try
                        {
                            if (s == null)
                            {
                                Console.Error.WriteLine("[REOPEN] Waiting for Switch 2 ({0})...", pinnedDeviceId ?? deviceFilter ?? "auto");
                                s = ReopenPinned(pinnedDeviceId, deviceFilter, 20000);
                                if (s == null) throw new IOException("Timed out waiting for Switch 2 USB reconnect");
                            }
                            pkt = s.MtpReadCommand(OP_NAND_READ_CHUNK, prms, out rc);
                            if (rc == 0x2001 && pkt.Length >= 64) { lastEx = null; break; }
                            lastEx = new IOException("Bad MTP chunk response 0x" + rc.ToString("X4") + " len=" + pkt.Length);
                        }
                        catch (Exception ex)
                        {
                            lastEx = ex;
                        }
                        Console.Error.WriteLine("\n[RETRY {0}/{1}] BIS {2} @0x{3:X}: {4} (HR=0x{5:X8})",
                            attempt + 1, maxAttempts, p.id, off, lastEx.Message, (uint)lastEx.HResult);
                        bool isTransportErr = ((uint)lastEx.HResult == 0x80070141u) ||
                                              ((uint)lastEx.HResult == 0x8007001Fu) ||
                                              (lastEx.Message != null && lastEx.Message.Contains("READ_DATA"));
                        bool needReopen = (attempt >= 1) || isTransportErr;
                        if (attempt < maxAttempts - 1)
                        {
                            int[] retryDelays = { 2000, 3000, 4000, 5000, 6000 };
                            if (needReopen)
                            {
                                try { if (s != null) s.Dispose(); } catch { }
                                s = null;
                                Thread.Sleep(retryDelays[Math.Min(attempt, retryDelays.Length - 1)]);
                                Console.Error.WriteLine("[REOPEN] Waiting for Switch 2 ({0}) to reconnect...", pinnedDeviceId ?? deviceFilter ?? "auto");
                                var reopened = ReopenPinned(pinnedDeviceId, deviceFilter, 20000);
                                if (reopened != null) s = reopened;
                            }
                            else
                            {
                                Thread.Sleep(1500);
                            }
                        }
                    }
                    if (lastEx != null) throw lastEx;

                    uint magic = BitConverter.ToUInt32(pkt, 0);
                    uint rPart = BitConverter.ToUInt32(pkt, 8);
                    uint rFlags = BitConverter.ToUInt32(pkt, 12);
                    ulong rOff = BitConverter.ToUInt64(pkt, 16);
                    uint rawLen = BitConverter.ToUInt32(pkt, 24);
                    uint payLen = BitConverter.ToUInt32(pkt, 28);
                    if (magic != NMTP_MAGIC || rPart != p.id || rOff != off || rawLen == 0 ||
                        64u + payLen > (uint)pkt.Length || (uint)pkt.Length > 64u + payLen + 32u)
                        throw new InvalidDataException(string.Format("Corrupt chunk hdr magic=0x{0:X8} part={1} off={2} raw={3} pay={4} pkt={5}", magic, rPart, rOff, rawLen, payLen, pkt.Length));

                    byte[] frameToWrite = null;
                    if ((rFlags & NMTP_HDR_ALL_ZERO) != 0)
                    {
                        byte[] expectedZero;
                        if (!zeroShaCache.TryGetValue((int)rawLen, out expectedZero))
                        {
                            expectedZero = MakeZeroSha256((int)rawLen);
                            zeroShaCache[(int)rawLen] = expectedZero;
                        }
                        if (!BytesEqual(expectedZero, pkt, 32, 32))
                            throw new InvalidDataException("Zero-chunk SHA-256 mismatch at 0x" + off.ToString("X"));
                        zeroDone += rawLen;
                        if ((rFlags & NMTP_HDR_ZSTD) != 0)
                        {
                            byte[] cachedFrame;
                            bool frameOk = verifiedZeroFrameCache.TryGetValue((int)rawLen, out cachedFrame) &&
                                           cachedFrame.Length == (int)payLen &&
                                           BytesEqual(cachedFrame, pkt, 64, (int)payLen);
                            if (!frameOk)
                            {
                                byte[] chk = verifier.VerifyFrame(pkt, 64, (int)payLen, (int)rawLen);
                                if (!BytesEqual(chk, pkt, 32, 32))
                                    throw new InvalidDataException("Zero-chunk Zstd frame verify failed at 0x" + off.ToString("X"));
                                byte[] copy = new byte[payLen];
                                Buffer.BlockCopy(pkt, 64, copy, 0, (int)payLen);
                                verifiedZeroFrameCache[(int)rawLen] = copy;
                            }
                            fs.Write(pkt, 64, (int)payLen);
                            zstOffset += payLen;
                        }
                        else
                        {
                            frameToWrite = WrapRawAsUncompressedZstdFrame(pkt, 64, (int)payLen);
                            fs.Write(frameToWrite, 0, frameToWrite.Length);
                            zstOffset += (ulong)frameToWrite.Length;
                        }
                    }
                    else if ((rFlags & NMTP_HDR_ZSTD) != 0)
                    {
                        byte[] chk = verifier.VerifyFrame(pkt, 64, (int)payLen, (int)rawLen);
                        if (!BytesEqual(chk, pkt, 32, 32))
                            throw new InvalidDataException("Chunk Zstd/SHA-256 mismatch at 0x" + off.ToString("X"));
                        fs.Write(pkt, 64, (int)payLen);
                        zstOffset += payLen;
                    }
                    else
                    {
                        // Raw high-entropy payload: verify SHA-256 and wrap in valid RFC8878 raw Zstd frame (zero CPU cost!).
                        using (var sha = SHA256.Create())
                        {
                            byte[] chk = sha.ComputeHash(pkt, 64, (int)payLen);
                            if (!BytesEqual(chk, pkt, 32, 32))
                                throw new InvalidDataException("Raw chunk SHA-256 mismatch at 0x" + off.ToString("X"));
                        }
                        frameToWrite = WrapRawAsUncompressedZstdFrame(pkt, 64, (int)payLen);
                        fs.Write(frameToWrite, 0, frameToWrite.Length);
                        zstOffset += (ulong)frameToWrite.Length;
                    }

                    byte[] shaCopy = new byte[32];
                    Buffer.BlockCopy(pkt, 32, shaCopy, 0, 32);
                    pendingDigests.Add(string.Format("{0} {1} {2}", off, rawLen, Hex(shaCopy)));

                    off += rawLen;
                    rawDone += rawLen;
                    wireDone += (ulong)pkt.Length;

                    if ((totalChunks + pendingDigests.Count) % 64 == 0)
                    {
                        GC.Collect(0, GCCollectionMode.Optimized);
                    }
                    if (maxBytesOverride == 0 && (pendingDigests.Count >= 16 || off == targetSize))
                    {
                        fs.Flush();
                        FlushResumeCheckpoint(chunksPath, resumePath, off, zstOffset, ref totalChunks, pendingDigests);
                    }

                    double sec = sw.Elapsed.TotalSeconds;
                    if (sec - lastPrint >= 1.5 || off == targetSize)
                    {
                        double rawMbs = sec > 0 ? (rawDone / 1048576.0) / sec : 0;
                        double wireMbs = sec > 0 ? (wireDone / 1048576.0) / sec : 0;
                        double pct = targetSize > 0 ? (100.0 * off / targetSize) : 100.0;
                        double zpct = rawDone > 0 ? (100.0 * zeroDone / rawDone) : 0;
                        double ratio = rawDone > 0 ? (100.0 * zstOffset / off) : 0;
                        Console.Write("\r[{0}] {1:F1}% | {2}/{3} | raw {4:F1} MB/s | usb {5:F1} MB/s | zero {6:F1}% | zst {7:F1}%   ",
                            p.alias != "" ? p.alias : p.name, pct, FmtSize(off), FmtSize(targetSize), rawMbs, wireMbs, zpct, ratio);
                        lastPrint = sec;
                    }
                }
            }
            Console.WriteLine();

            if (maxBytesOverride == 0)
            {
                FinalizeSha256FromChunks(p, zstPath, chunksPath, resumePath, shaPath, zstOffset, totalChunks);
                Console.WriteLine("[OK] Saved {0} ({1}, raw {2}) in {3:F1}s", Path.GetFileName(zstPath), FmtSize(zstOffset), FmtSize(p.size), sw.Elapsed.TotalSeconds);
            }
            else
            {
                Console.WriteLine("[BENCH] {0}: raw={1} usb={2} zst={3} zero={4} time={5:F2}s ({6:F1} MB/s raw, {7:F1} MB/s usb)",
                    p.name, FmtSize(rawDone), FmtSize(wireDone), FmtSize(zstOffset), FmtSize(zeroDone),
                    sw.Elapsed.TotalSeconds,
                    rawDone / 1048576.0 / Math.Max(0.001, sw.Elapsed.TotalSeconds),
                    wireDone / 1048576.0 / Math.Max(0.001, sw.Elapsed.TotalSeconds));
            }
        }

        private static byte[] ReadIStreamAll(IStream st, ulong expectedSize)
        {
            using (var ms = new MemoryStream(expectedSize > 0 && expectedSize < int.MaxValue ? (int)expectedSize : 4096))
            {
                byte[] buf = new byte[256 * 1024];
                IntPtr readPtr = Marshal.AllocCoTaskMem(4);
                try
                {
                    while (true)
                    {
                        st.Read(buf, buf.Length, readPtr);
                        int got = Marshal.ReadInt32(readPtr);
                        if (got <= 0) break;
                        ms.Write(buf, 0, got);
                    }
                }
                finally { Marshal.FreeCoTaskMem(readPtr); }
                return ms.ToArray();
            }
        }

        private static void StreamToZstdFile(WpdSession s, string zstdExe, WpdObjInfo fileObj, Stream zstOut, bool appendFrame, int zstdLevel, out string rawShaHex, out ulong rawBytes)
        {
            uint optBuf;
            var st = s.OpenReadStream(fileObj.Id, out optBuf);
            int bufSize = (int)Math.Max(1024 * 1024u, Math.Min(4u * 1024 * 1024, optBuf));
            byte[] buf = new byte[bufSize];
            IntPtr readPtr = Marshal.AllocCoTaskMem(4);

            var psi = new ProcessStartInfo
            {
                FileName = zstdExe,
                Arguments = string.Format("-q -T0 -{0} --check -c", zstdLevel < 0 ? 1 : zstdLevel),
                UseShellExecute = false,
                RedirectStandardInput = true,
                RedirectStandardOutput = true,
                RedirectStandardError = true,
                CreateNoWindow = true
            };

            var sw = Stopwatch.StartNew();
            double lastPrint = 0;
            rawBytes = 0;
            using (var sha = SHA256.Create())
            using (var proc = Process.Start(psi))
            {
                var copyTask = Task.Run(() => proc.StandardOutput.BaseStream.CopyTo(zstOut));
                try
                {
                    while (true)
                    {
                        st.Read(buf, buf.Length, readPtr);
                        int got = Marshal.ReadInt32(readPtr);
                        if (got <= 0) break;
                        sha.TransformBlock(buf, 0, got, null, 0);
                        proc.StandardInput.BaseStream.Write(buf, 0, got);
                        rawBytes += (ulong)got;
                        double sec = sw.Elapsed.TotalSeconds;
                        if (sec - lastPrint >= 1.5)
                        {
                            Console.Write("\r  [STD] {0}: {1}/{2} ({3:F1} MB/s)   ", fileObj.Name, FmtSize(rawBytes), FmtSize(fileObj.Size), rawBytes / 1048576.0 / Math.Max(0.001, sec));
                            lastPrint = sec;
                        }
                    }
                    proc.StandardInput.BaseStream.Close();
                    copyTask.Wait();
                    proc.WaitForExit();
                    if (proc.ExitCode != 0) throw new InvalidOperationException("zstd failed rc=" + proc.ExitCode);
                }
                finally
                {
                    Marshal.FreeCoTaskMem(readPtr);
                    Marshal.ReleaseComObject(st);
                }
                sha.TransformFinalBlock(new byte[0], 0, 0);
                rawShaHex = Hex(sha.Hash);
            }
            Console.WriteLine("\r  [STD] {0}: {1} done in {2:F1}s ({3:F1} MB/s)   ", fileObj.Name, FmtSize(rawBytes), sw.Elapsed.TotalSeconds, rawBytes / 1048576.0 / Math.Max(0.001, sw.Elapsed.TotalSeconds));
        }

        private static string ReadLastShaText(WpdSession s, string rawStorageId)
        {
            foreach (var ch in s.ListChildren(rawStorageId))
            {
                if (string.Equals(ch.Name, "last_read.sha256", StringComparison.OrdinalIgnoreCase))
                {
                    uint opt;
                    var st = s.OpenReadStream(ch.Id, out opt);
                    try { return Encoding.UTF8.GetString(ReadIStreamAll(st, ch.Size)); }
                    finally { Marshal.ReleaseComObject(st); }
                }
            }
            return "";
        }

        private static void PullProdinfof(WpdSession s, string outDir)
        {
            WpdObjInfo prodStorage = null;
            foreach (var st in s.ListChildren("DEVICE"))
            {
                if (st.Name.ToLowerInvariant().Contains("prodinfof")) { prodStorage = st; break; }
            }
            if (prodStorage == null)
            {
                Console.WriteLine("[WARN] PRODINFOF (BIS 28) storage not exposed by console.");
                return;
            }
            string rootOut = Path.Combine(outDir, "28_CalibrationFile_PRODINFOF");
            Directory.CreateDirectory(rootOut);
            var shaLines = new List<string>();
            var treeLines = new List<string>();
            int files = 0;
            ulong bytes = 0;

            Action<string, string> walk = null;
            walk = (objId, rel) =>
            {
                foreach (var ch in s.ListChildren(objId))
                {
                    string childRel = string.IsNullOrEmpty(rel) ? ch.Name : rel + "/" + ch.Name;
                    string dstPath = Path.Combine(rootOut, childRel.Replace('/', Path.DirectorySeparatorChar));
                    if (ch.IsFolder)
                    {
                        Directory.CreateDirectory(dstPath);
                        treeLines.Add("D " + childRel);
                        walk(ch.Id, childRel);
                    }
                    else
                    {
                        Directory.CreateDirectory(Path.GetDirectoryName(dstPath));
                        uint opt;
                        var st = s.OpenReadStream(ch.Id, out opt);
                        byte[] data;
                        try { data = ReadIStreamAll(st, ch.Size); }
                        finally { Marshal.ReleaseComObject(st); }
                        File.WriteAllBytes(dstPath, data);
                        using (var sha = SHA256.Create())
                        {
                            string hx = Hex(sha.ComputeHash(data));
                            shaLines.Add(hx + "  28_CalibrationFile_PRODINFOF/" + childRel);
                        }
                        treeLines.Add("F " + data.Length + " " + childRel);
                        files++;
                        bytes += (ulong)data.Length;
                    }
                }
            };
            walk(prodStorage.Id, "");
            File.WriteAllLines(Path.Combine(outDir, "28_CalibrationFile_PRODINFOF.sha256"), shaLines.ToArray());
            File.WriteAllLines(Path.Combine(outDir, "28_CalibrationFile_PRODINFOF.tree.txt"), treeLines.ToArray());
            Console.WriteLine("[OK] PRODINFOF (BIS 28): {0} files, {1}", files, FmtSize(bytes));
        }

        private static void PullStandardFallback(WpdSession s, string zstdExe, string outDir, HashSet<string> wantedIds, int zstdLevel, bool resume)
        {
            WpdObjInfo rawStorage = null;
            foreach (var st in s.ListChildren("DEVICE"))
            {
                if (st.Name.ToLowerInvariant().Contains("nand")) { rawStorage = st; break; }
            }
            if (rawStorage == null) throw new InvalidOperationException("NAND Raw storage not found.");
            Directory.CreateDirectory(outDir);

            var rootChildren = s.ListChildren(rawStorage.Id);
            WpdObjInfo partsDir = null;
            // Pass 1: fetch partitions.txt and locate parts/ folder before scanning .bin files.
            foreach (var ch in rootChildren)
            {
                if (ch.Name == "partitions.txt")
                {
                    uint opt;
                    var st = s.OpenReadStream(ch.Id, out opt);
                    try { File.WriteAllBytes(Path.Combine(outDir, "partitions.txt"), ReadIStreamAll(st, ch.Size)); }
                    finally { Marshal.ReleaseComObject(st); }
                }
                else if (ch.IsFolder && ch.Name == "parts")
                {
                    partsDir = ch;
                }
            }

            int backedUp = 0;
            // Pass 2: stream requested .bin partitions.
            foreach (var ch in rootChildren)
            {
                if (!ch.IsFolder && ch.Name.EndsWith(".bin", StringComparison.OrdinalIgnoreCase))
                {
                    string prefix = ch.Name.Length >= 2 ? ch.Name.Substring(0, 2) : "";
                    uint idNum;
                    bool isSelected = wantedIds == null || (uint.TryParse(prefix, out idNum) && wantedIds.Contains(idNum.ToString()));
                    if (!isSelected) continue;

                    // Use 2 GiB parts/ slices for huge partitions (> 2 GiB) for resume + 32-bit MTP safety.
                    if (ch.Size > 2UL * 1024 * 1024 * 1024 && partsDir != null)
                    {
                        string stem = ch.Name.Substring(0, ch.Name.Length - 4);
                        string zstPath = Path.Combine(outDir, ch.Name + ".zst");
                        string shaPath = Path.Combine(outDir, ch.Name + ".sha256");
                        var slices = new List<WpdObjInfo>();
                        foreach (var sl in s.ListChildren(partsDir.Id))
                            if (sl.Name.StartsWith(stem + ".part", StringComparison.OrdinalIgnoreCase)) slices.Add(sl);
                        slices.Sort((a, b) => string.CompareOrdinal(a.Name, b.Name));

                        var shaLines = new List<string>();
                        if (resume && File.Exists(shaPath)) shaLines.AddRange(File.ReadAllLines(shaPath));
                        using (var zstOut = new FileStream(zstPath, resume && shaLines.Count > 0 ? FileMode.Append : FileMode.Create, FileAccess.Write, FileShare.Read, 4 * 1024 * 1024))
                        {
                            for (int i = 0; i < slices.Count; i++)
                            {
                                var sl = slices[i];
                                if (resume && shaLines.Exists(l => l.EndsWith("  " + sl.Name)))
                                {
                                    Console.WriteLine("  [RESUME SKIP] {0}", sl.Name);
                                    continue;
                                }
                                string pcSha; ulong rawBytes;
                                StreamToZstdFile(s, zstdExe, sl, zstOut, true, zstdLevel, out pcSha, out rawBytes);
                                string swShaTxt = ReadLastShaText(s, rawStorage.Id);
                                if (!string.IsNullOrEmpty(swShaTxt) && !swShaTxt.Contains(pcSha))
                                    throw new InvalidDataException("SHA mismatch vs Switch for " + sl.Name + "\nPC=" + pcSha + "\nSW=" + swShaTxt);
                                shaLines.Add(pcSha + "  " + sl.Name);
                                File.WriteAllLines(shaPath, shaLines.ToArray());
                            }
                        }
                        Console.WriteLine("[OK] {0}.zst complete ({1} slices verified)", ch.Name, slices.Count);
                        backedUp++;
                    }
                    else
                    {
                        string zstPath = Path.Combine(outDir, ch.Name + ".zst");
                        string shaPath = Path.Combine(outDir, ch.Name + ".sha256");
                        string pcSha; ulong rawBytes;
                        using (var zstOut = new FileStream(zstPath, FileMode.Create, FileAccess.Write, FileShare.Read, 4 * 1024 * 1024))
                            StreamToZstdFile(s, zstdExe, ch, zstOut, false, zstdLevel, out pcSha, out rawBytes);
                        string swShaTxt = ReadLastShaText(s, rawStorage.Id);
                        if (!string.IsNullOrEmpty(swShaTxt) && !swShaTxt.Contains(pcSha))
                            throw new InvalidDataException("SHA mismatch vs Switch for " + ch.Name + "\nPC=" + pcSha + "\nSW=" + swShaTxt);
                        File.WriteAllText(shaPath, pcSha + "  " + ch.Name + "\n");
                        Console.WriteLine("[OK] {0}.zst verified sha256={1}", ch.Name, pcSha.Substring(0, 12));
                        backedUp++;
                    }
                }
            }
            if (backedUp == 0)
                throw new InvalidOperationException("No requested partitions were backed up in standard mode (check connection / --parts filter).");
        }

        private static int CmdSelfTest(string zstdExe)
        {
            Console.WriteLine("=== NandMtpPull offline selftest ===");
            // 1. WPD COM vtable enumeration smoke test
            var devs = WpdSession.EnumerateDevices();
            Console.WriteLine("[PASS] WPD COM enumeration OK ({0} devices)", devs.Count);

            // 2. Test multi-frame Zstd concatenation (all-zero + patterned + RFC8878 raw frame) + persistent verifier + zstd -t
            string tmp = Path.Combine(Path.GetTempPath(), "nand-mtp-selftest-" + Process.GetCurrentProcess().Id);
            Directory.CreateDirectory(tmp);
            try
            {
                string zstFile = Path.Combine(tmp, "mixed.bin.zst");
                byte[] zeros = new byte[1024 * 1024];
                byte[] pat = new byte[512 * 1024];
                for (int i = 0; i < pat.Length; i++) pat[i] = (byte)((i * 31) & 0xFF);
                byte[] rnd = new byte[300 * 1024];
                new Random(42).NextBytes(rnd);

                byte[] f0 = CompressBufferToZstdFrame(zstdExe, zeros, 0, zeros.Length, 1);
                byte[] f1 = CompressBufferToZstdFrame(zstdExe, pat, 0, pat.Length, 1);
                byte[] f2 = WrapRawAsUncompressedZstdFrame(rnd, 0, rnd.Length);
                Console.WriteLine("[INFO] zstdExe={0} f0={1}B f1={2}B f2={3}B", zstdExe, f0.Length, f1.Length, f2.Length);

                byte[] expSha0, expSha1, expSha2, expWhole;
                using (var sha = SHA256.Create())
                {
                    expSha0 = sha.ComputeHash(zeros);
                    expSha1 = sha.ComputeHash(pat);
                    expSha2 = sha.ComputeHash(rnd);
                    using (var all = new MemoryStream())
                    {
                        all.Write(zeros, 0, zeros.Length);
                        all.Write(pat, 0, pat.Length);
                        all.Write(rnd, 0, rnd.Length);
                        expWhole = sha.ComputeHash(all.ToArray());
                    }
                }

                string verifierMode;
                using (var v = new ZstdStreamVerifier(zstdExe))
                using (var fs = File.Create(zstFile))
                {
                    verifierMode = v.UsingNativeDll ? "libzstd.dll" : "zstd.exe fallback";
                    if (!BytesEqual(v.VerifyFrame(f0, 0, f0.Length, zeros.Length), expSha0, 0, 32)) throw new Exception("f0 sha");
                    fs.Write(f0, 0, f0.Length);
                    if (!BytesEqual(v.VerifyFrame(f1, 0, f1.Length, pat.Length), expSha1, 0, 32)) throw new Exception("f1 sha");
                    fs.Write(f1, 0, f1.Length);
                    if (!BytesEqual(v.VerifyFrame(f2, 0, f2.Length, rnd.Length), expSha2, 0, 32)) throw new Exception("f2 sha");
                    fs.Write(f2, 0, f2.Length);
                }
                Console.WriteLine("[PASS] ZstdStreamVerifier [{0}] OK (zero={1}B, pat={2}B, raw-wrap={3}B)", verifierMode, f0.Length, f1.Length, f2.Length);

                // Verify with official zstd.exe -t and full decompress SHA-256
                string decFile = Path.Combine(tmp, "mixed.bin");
                using (var p = Process.Start(new ProcessStartInfo { FileName = zstdExe, Arguments = "-q -d -c \"" + zstFile + "\"", UseShellExecute = false, RedirectStandardOutput = true, CreateNoWindow = true }))
                using (var outFs = File.Create(decFile))
                {
                    p.StandardOutput.BaseStream.CopyTo(outFs);
                    p.WaitForExit();
                    if (p.ExitCode != 0) throw new Exception("zstd -d failed rc=" + p.ExitCode);
                }
                byte[] gotWhole;
                using (var sha = SHA256.Create()) gotWhole = sha.ComputeHash(File.ReadAllBytes(decFile));
                if (!BytesEqual(gotWhole, expWhole, 0, 32)) throw new Exception("whole sha mismatch");
                Console.WriteLine("[PASS] zstd.exe full multi-frame decode + SHA-256 round-trip OK ({0})", Hex(gotWhole).Substring(0, 16));

                // 3. Test legacy multi-line .resume migration -> .chunks append -> final .sha256 assembly
                string testZst = Path.Combine(tmp, "legacy.bin.zst");
                string testRes = testZst + ".resume";
                string testChk = testZst + ".chunks";
                string testSha = Path.Combine(tmp, "legacy.bin.sha256");
                File.WriteAllBytes(testZst, new byte[4096]);
                File.WriteAllLines(testRes, new[] {
                    "8388608",
                    "4096",
                    "0 4194304 aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
                    "4194304 4194304 bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
                });
                ulong sOff, zOff;
                long cCnt;
                if (!LoadResumeState(testZst, 16777216UL, out sOff, out zOff, out cCnt) || sOff != 8388608UL || zOff != 4096UL || cCnt != 2)
                    throw new Exception("legacy resume migrate failed");
                if (!File.Exists(testChk) || File.ReadAllLines(testRes).Length != 3)
                    throw new Exception("legacy resume compact rewrite failed");
                var pend = new List<string> { "8388608 4194304 cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc" };
                FlushResumeCheckpoint(testChk, testRes, 12582912UL, 6144UL, ref cCnt, pend);
                if (cCnt != 3) throw new Exception("append chunk count failed");
                var dummyPart = new PartEntry { id = 99, name = "Test", size = 12582912UL, filename = "legacy.bin" };
                FinalizeSha256FromChunks(dummyPart, testZst, testChk, testRes, testSha, 6144UL, cCnt);
                string finalShaTxt = File.ReadAllText(testSha);
                if (!finalShaTxt.Contains("# chunks=3") || !finalShaTxt.Contains("aaaaaaaa") || !finalShaTxt.Contains("cccccccc"))
                    throw new Exception("final sha256 assembly failed");
                if (File.Exists(testRes) || File.Exists(testChk))
                    throw new Exception("resume/chunks cleanup failed");
                Console.WriteLine("[PASS] Legacy .resume -> .chunks migration & final .sha256 OK");
                return 0;
            }
            finally
            {
                try { Directory.Delete(tmp, true); } catch { }
            }
        }

        static int Main(string[] args)
        {
            // Prevent .NET Framework 4 Process.StandardInput from prepending a 3-byte UTF-8 BOM (EF BB BF)
            // when the host console codepage is 65001 (e.g. Windows UTF-8 locale / GitHub Actions runners).
            try { Console.InputEncoding = new UTF8Encoding(false); } catch { }
            try { Console.OutputEncoding = new UTF8Encoding(false); } catch { }

            if (args.Length == 0)
            {
                Console.WriteLine("Usage:");
                Console.WriteLine("  NandMtpPull.exe list [--device filter]");
                Console.WriteLine("  NandMtpPull.exe bench [--part 20] [--mb 256] [--mode auto|fast|standard]");
                Console.WriteLine("  NandMtpPull.exe backup --out E:\\Switch2-NAND-Backup [--parts all|0,10,27,28,20] [--mode auto|fast|standard] [--chunk-mb 8] [--zstd-level -3] [--resume]");
                Console.WriteLine("  NandMtpPull.exe selftest");
                return 1;
            }

            string zstdExe = FindZstd();
            if (zstdExe == null)
            {
                Console.Error.WriteLine("zstd.exe not found.");
                return 1;
            }

            string cmd = args[0].ToLowerInvariant();
            string outDir = @"E:\Switch2-NAND-Backup";
            string partsArg = "all";
            string mode = "auto";
            string deviceFilter = null;
            int chunkMb = 4;
            int zstdLevel = -3;
            bool resume = true;
            uint benchPart = 20;
            int benchMb = 256;

            for (int i = 1; i < args.Length; i++)
            {
                switch (args[i])
                {
                    case "--out": if (i + 1 < args.Length) outDir = args[++i]; break;
                    case "--parts": if (i + 1 < args.Length) partsArg = args[++i]; break;
                    case "--mode": if (i + 1 < args.Length) mode = args[++i].ToLowerInvariant(); break;
                    case "--device": if (i + 1 < args.Length) deviceFilter = args[++i]; break;
                    case "--chunk-mb": if (i + 1 < args.Length) chunkMb = int.Parse(args[++i]); break;
                    case "--zstd-level": if (i + 1 < args.Length) zstdLevel = int.Parse(args[++i]); break;
                    case "--resume": resume = true; break;
                    case "--no-resume": resume = false; break;
                    case "--part": if (i + 1 < args.Length) benchPart = uint.Parse(args[++i]); break;
                    case "--mb": if (i + 1 < args.Length) benchMb = int.Parse(args[++i]); break;
                }
            }

            try
            {
                if (cmd == "selftest") return CmdSelfTest(zstdExe);
                if (cmd == "list") return CmdList(deviceFilter, mode);

                WpdSession s = OpenSwitch(deviceFilter);
                try
                {
                    if (s == null) return 1;
                    string err;
                    var manifest = (mode == "standard") ? null : TryVendorList(s, out err);
                    bool useFast = manifest != null;
                    if (mode == "fast" && !useFast)
                    {
                        Console.Error.WriteLine("Fast mode requested but vendor 0x9901 failed.");
                        return 2;
                    }
                    if (!useFast) Console.WriteLine("[INFO] Using standard MTP streaming mode (with PC-side zstd -T0 + Switch SHA-256 verification).");
                    Console.Out.Flush();

                    if (cmd == "bench")
                    {
                        if (useFast)
                        {
                            var pe = manifest.partitions.Find(x => x.id == benchPart && x.kind == "raw" && x.openable);
                            if (pe == null) { Console.Error.WriteLine("Partition {0} not raw openable.", benchPart); return 1; }
                            string tmpDir = Path.Combine(Path.GetTempPath(), "nand-mtp-bench");
                            try { PullPartitionFast(ref s, deviceFilter, zstdExe, pe, tmpDir, (uint)(chunkMb * 1024 * 1024), zstdLevel, false, (ulong)benchMb * 1024 * 1024); }
                            finally { try { Directory.Delete(tmpDir, true); } catch { } }
                            return 0;
                        }
                        Console.Error.WriteLine("Standard-mode bench: run `backup --parts 0` (BOOT0 is small and fast).");
                        return 1;
                    }

                    if (cmd == "backup")
                    {
                        Directory.CreateDirectory(outDir);
                        HashSet<string> wanted = null;
                        if (partsArg != "all")
                        {
                            wanted = new HashSet<string>(partsArg.Split(new[] { ',' }, StringSplitOptions.RemoveEmptyEntries));
                        }

                        // Always back up PRODINFOF (BIS 28) if selected or "all".
                        if (wanted == null || wanted.Contains("28"))
                        {
                            PullProdinfof(s, outDir);
                            Console.Out.Flush();
                        }

                        if (useFast)
                        {
                            File.WriteAllText(Path.Combine(outDir, "manifest.json"), new JavaScriptSerializer().Serialize(manifest));
                            // Dump smaller partitions first (0, 10, 27, ...) and huge UserDataRoot (20) last!
                            var rawParts = manifest.partitions.FindAll(x => x.kind == "raw" && x.openable && (wanted == null || wanted.Contains(x.id.ToString())));
                            rawParts.Sort((a, b) => a.size.CompareTo(b.size));
                            foreach (var pe in rawParts)
                            {
                                Console.WriteLine("\n=== Backing up BIS {0} ({1}, {2}) [FAST] ===", pe.id, pe.name, FmtSize(pe.size));
                                Console.Out.Flush();
                                PullPartitionFast(ref s, deviceFilter, zstdExe, pe, outDir, (uint)(chunkMb * 1024 * 1024), zstdLevel, resume, 0);
                            }
                        }
                        else
                        {
                            PullStandardFallback(s, zstdExe, outDir, wanted, zstdLevel, resume);
                        }
                        Console.WriteLine("\nALL REQUESTED BACKUPS COMPLETED -> {0}", outDir);
                        Console.Out.Flush();
                        return 0;
                    }
                }
                finally
                {
                    if (s != null) s.Dispose();
                }
                return 1;
            }
            catch (Exception ex)
            {
                Console.Error.WriteLine("[FATAL] " + ex.ToString());
                Console.Error.Flush();
                return 1;
            }
        }
    }
}
