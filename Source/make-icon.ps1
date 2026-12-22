# The app's icon: a USB plug and its cable, with a check mark in white, on a pink-to-orange tile. PNG frames 16..256 px.
# The tile fills the same share of the picture as Windows Chosen Utilities' icon, so both look the same size.
param([string]$Out = "$PSScriptRoot\app.ico", [string]$Png)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System; using System.Drawing; using System.Drawing.Drawing2D; using System.Drawing.Imaging;
public static class PortIcon {
    static GraphicsPath Round(float x, float y, float w, float h, float rt, float rb) {
        var p = new GraphicsPath();
        p.AddArc(x, y, 2 * rt, 2 * rt, 180, 90); p.AddArc(x + w - 2 * rt, y, 2 * rt, 2 * rt, 270, 90);
        p.AddArc(x + w - 2 * rb, y + h - 2 * rb, 2 * rb, 2 * rb, 0, 90); p.AddArc(x, y + h - 2 * rb, 2 * rb, 2 * rb, 90, 90);
        p.CloseFigure(); return p;
    }
    static Pen P(Brush b, float w) { return new Pen(b, w) { StartCap = LineCap.Round, EndCap = LineCap.Round, LineJoin = LineJoin.Round }; }
    static int C(double v) { return (int)Math.Max(0, Math.Min(255, Math.Round(v))); }
    static Bitmap Big(int n, float inset, bool small) {
        float tile = n - 2 * inset;
        var bg = new Bitmap(n, n, PixelFormat.Format32bppArgb);
        var px = new int[n * n];
        for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
            double u = (x + .5 - inset) / tile, v = (y + .5 - inset) / tile;
            px[y * n + x] = 255 << 24 | 255 << 16 | C(17.45 + 50.8 * u + 55.8 * v) << 8 | C(125.2 - 57.4 * u - 63.4 * v);
        }
        var d = bg.LockBits(new Rectangle(0, 0, n, n), ImageLockMode.WriteOnly, bg.PixelFormat);
        System.Runtime.InteropServices.Marshal.Copy(px, 0, d.Scan0, px.Length); bg.UnlockBits(d);
        var b = new Bitmap(n, n, PixelFormat.Format32bppArgb);
        using (var g = Graphics.FromImage(b)) using (var tb = new TextureBrush(bg)) {
            g.SmoothingMode = SmoothingMode.AntiAlias; g.PixelOffsetMode = PixelOffsetMode.HighQuality;
            float k = tile / 100, r = tile * .211f;
            using (var t = Round(inset, inset, tile, tile, r, r)) g.FillPath(tb, t);
            Func<float, float> X = v => inset + v * k;
            var check = new[] { new PointF(X(39), X(48.8f)), new PointF(X(47), X(56.8f)), new PointF(X(61.5f), X(41.6f)) };
            float gap = small ? 0 : 2.2f;
            using (var p = Round(X(35.5f), X(17), 29 * k, (15 - gap) * k, 3.5f * k, .6f * k)) g.FillPath(Brushes.White, p);
            if (!small) foreach (float x in new[] { 41.2f, 53.6f }) using (var p = Round(X(x), X(21.4f), 5.2f * k, 5.2f * k, 1 * k, 1 * k)) g.FillPath(tb, p);
            using (var p = Round(X(26.5f), X(32), 47 * k, 35 * k, 6 * k, 12 * k)) g.FillPath(Brushes.White, p);
            using (var w = P(Brushes.White, (small ? 7.5f : 6) * k)) using (var p = new GraphicsPath()) {
                p.AddLine(X(50), X(64), X(50), X(70)); p.AddArc(X(50), X(60), 20 * k, 20 * k, 180, -90); p.AddLine(X(60), X(80), X(73), X(80));
                g.DrawPath(w, p);
            }
            using (var w = P(tb, (small ? 8 : 6.4f) * k)) g.DrawLines(w, check);
        }
        bg.Dispose(); return b;
    }
    public static Bitmap Draw(int s) {
        const int q = 8;                                   // drawn 8 times as large, then averaged
        float inset = s * 23f / 512; if (s >= 24 && s < 64) inset = Math.Max(1, (float)Math.Round(inset));
        var o = new Bitmap(s, s, PixelFormat.Format32bppArgb);
        using (var b = Big(s * q, inset * q, s <= 32)) {
            var d = b.LockBits(new Rectangle(0, 0, s * q, s * q), ImageLockMode.ReadOnly, b.PixelFormat);
            var p = new int[s * q * s * q]; System.Runtime.InteropServices.Marshal.Copy(d.Scan0, p, 0, p.Length); b.UnlockBits(d);
            for (int y = 0; y < s; y++) for (int x = 0; x < s; x++) {
                double a = 0, r = 0, gr = 0, bl = 0;
                for (int j = 0; j < q; j++) for (int i = 0; i < q; i++) {
                    int c = p[(y * q + j) * s * q + x * q + i], al = c >> 24 & 255;
                    a += al; r += al * (c >> 16 & 255); gr += al * (c >> 8 & 255); bl += al * (c & 255);
                }
                if (a > 0) o.SetPixel(x, y, Color.FromArgb(C(a / (q * q)), C(r / a), C(gr / a), C(bl / a)));
            }
        }
        return o;
    }
}
'@
if ($Png) { $b = [PortIcon]::Draw(512); $b.Save($Png, [System.Drawing.Imaging.ImageFormat]::Png); $b.Dispose() }
$frames = foreach ($s in 16, 20, 24, 32, 40, 48, 64, 96, 128, 256) {
    $bmp = [PortIcon]::Draw($s)
    $ms = New-Object System.IO.MemoryStream
    $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
    , @($s, $ms.ToArray())
}
$mem = New-Object System.IO.MemoryStream
$bw = New-Object System.IO.BinaryWriter($mem)
$bw.Write([uint16]0); $bw.Write([uint16]1); $bw.Write([uint16]$frames.Count)
$off = 6 + 16 * $frames.Count
foreach ($fr in $frames) {
    $s = $fr[0]; $d = $fr[1]
    $bw.Write([byte]($s % 256)); $bw.Write([byte]($s % 256)); $bw.Write([byte]0); $bw.Write([byte]0)
    $bw.Write([uint16]1); $bw.Write([uint16]32); $bw.Write([uint32]$d.Length); $bw.Write([uint32]$off)
    $off += $d.Length
}
foreach ($fr in $frames) { $bw.Write([byte[]]$fr[1]) }
[System.IO.File]::WriteAllBytes($Out, $mem.ToArray())
"$Out`: $($frames.Count) frames"
