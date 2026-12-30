# Builds the 3D models of the harvestables and the common pickups:
#   GameData/Global/Items/Models/<Item>.glb   (one self-contained GLB each)
# Units are world units, y up, +Z faces the player for pickups.
#   harvestables stand on y = 0; pickups are centred on y = 0 (they float).
#
#   powershell -ExecutionPolicy Bypass -File tools\gen_collectible_meshes.ps1
$ErrorActionPreference = 'Stop'
$out = Join-Path (Split-Path $PSScriptRoot) 'GameData\Global\Items\Models'
New-Item -ItemType Directory -Force $out | Out-Null
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System; using System.Collections.Generic; using System.Drawing; using System.Globalization; using System.IO; using System.Text;

public struct V {
  public double x, y, z; public V(double a, double b, double c) { x = a; y = b; z = c; }
  public static V operator +(V a, V b) { return new V(a.x + b.x, a.y + b.y, a.z + b.z); }
  public static V operator -(V a, V b) { return new V(a.x - b.x, a.y - b.y, a.z - b.z); }
  public static V operator *(V a, double s) { return new V(a.x * s, a.y * s, a.z * s); }
  public static V Cross(V a, V b) { return new V(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
  public static double Dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
  public double Len { get { return Math.Sqrt(x * x + y * y + z * z); } }
  public V Unit { get { double l = Len; return l < 1e-9 ? new V(0, 1, 0) : this * (1 / l); } }
}

// Two materials share one 4x4 tile atlas: 0 = lit, 1 = self-lit (oz_glow). Every surface is
// double-sided, so winding only has to agree with the normal, not point outwards.
public class Mesh {
  public List<float>[] P = { new List<float>(), new List<float>() }, N = { new List<float>(), new List<float>() }, T = { new List<float>(), new List<float>() };
  public List<int>[] I = { new List<int>(), new List<int>() };
  public Func<double, double, double[]>[] Tile = new Func<double, double, double[]>[16];
  public double Glow = 0.5; public Random R;
  public Mesh(int seed) { R = new Random(seed); }
  public double Rnd(double a, double b) { return a + (b - a) * R.NextDouble(); }

  int Vert(int m, V p, V n, int tile, double u, double v) {
    P[m].Add((float)p.x); P[m].Add((float)p.y); P[m].Add((float)p.z); N[m].Add((float)n.x); N[m].Add((float)n.y); N[m].Add((float)n.z);
    u = Math.Max(0, Math.Min(1, u)); v = Math.Max(0, Math.Min(1, v));
    T[m].Add((float)((tile % 4 + 0.07 + 0.86 * u) / 4)); T[m].Add((float)((tile / 4 + 0.07 + 0.86 * v) / 4)); return P[m].Count / 3 - 1;
  }
  public void Tri(int m, int tile, V a, V b, V c, double ua, double va, double ub, double vb, double uc, double vc) {
    V n = V.Cross(b - a, c - a); if (n.Len < 1e-10) return; n = n.Unit;
    int i = Vert(m, a, n, tile, ua, va); Vert(m, b, n, tile, ub, vb); Vert(m, c, n, tile, uc, vc); I[m].Add(i); I[m].Add(i + 1); I[m].Add(i + 2);
  }
  public void Grid(int m, int tile, V[,] g) {
    int a = g.GetLength(0), b = g.GetLength(1); var id = new int[a, b];
    for (int i = 0; i < a; i++) for (int j = 0; j < b; j++) {
      V du = g[Math.Min(i + 1, a - 1), j] - g[Math.Max(i - 1, 0), j], dv = g[i, Math.Min(j + 1, b - 1)] - g[i, Math.Max(j - 1, 0)];
      V d0 = g[0, j] - g[a - 1, j]; if (d0.Len < 1e-6 && (i == 0 || i == a - 1)) du = g[1, j] - g[a - 2, j];      // closed ring: no seam
      V n = V.Cross(du, dv); if (n.Len < 1e-10) { int k = j == 0 ? 1 : j - 1; du = g[Math.Min(i + 1, a - 1), k] - g[Math.Max(i - 1, 0), k]; n = V.Cross(du, dv); }
      id[i, j] = Vert(m, g[i, j], n.Unit, tile, i / (double)(a - 1), j / (double)(b - 1)); }
    for (int i = 0; i + 1 < a; i++) for (int j = 0; j + 1 < b; j++) {
      if ((g[i, j] - g[i + 1, j]).Len > 1e-7) { I[m].Add(id[i, j]); I[m].Add(id[i + 1, j]); I[m].Add(id[i + 1, j + 1]); }
      if ((g[i, j + 1] - g[i + 1, j + 1]).Len > 1e-7) { I[m].Add(id[i, j]); I[m].Add(id[i + 1, j + 1]); I[m].Add(id[i, j + 1]); } }
  }
  static V Perp(V d) { V r = Math.Abs(d.y) < 0.9 ? new V(0, 1, 0) : new V(1, 0, 0); return V.Cross(d, r).Unit; }

  public static V[] Path(int n, params V[] c) {              // Catmull-Rom through the points
    var o = new V[n + 1]; int s = c.Length - 1;
    for (int k = 0; k <= n; k++) { double t = k / (double)n * s; int i = Math.Min((int)t, s - 1); t -= i;
      V a = i > 0 ? c[i - 1] : c[0] * 2 - c[1], b = c[i], d = c[i + 1], e = i + 2 <= s ? c[i + 2] : c[s] * 2 - c[s - 1];
      o[k] = (b * 2 + (d - a) * t + (a * 2 - b * 5 + d * 4 - e) * (t * t) + (b * 3 - a - d * 3 + e) * (t * t * t)) * 0.5; }
    return o;
  }
  public void Tube(int m, int tile, V[] p, Func<double, double> rad, int sides) {
    int n = p.Length; var g = new V[sides + 1, n]; V s = Perp((p[1] - p[0]).Unit);
    for (int j = 0; j < n; j++) { V d = (p[Math.Min(j + 1, n - 1)] - p[Math.Max(j - 1, 0)]).Unit; s = (s - d * V.Dot(s, d)).Unit; V q = V.Cross(d, s); double r = rad(j / (double)(n - 1));
      for (int i = 0; i <= sides; i++) { double a = 2 * Math.PI * i / sides; g[i, j] = p[j] + s * (r * Math.Cos(a)) + q * (r * Math.Sin(a)); } }
    for (int j = 0; j < n; j++) g[sides, j] = g[0, j];
    Grid(m, tile, g);
  }
  // A blade along `p`; `side` is its width direction, `cup` lifts the edges off the midrib.
  public void Blade(int m, int tile, V[] p, V side, double w, Func<double, double> prof, double cup) {
    int n = p.Length; var g = new V[5, n];
    for (int j = 0; j < n; j++) { V d = (p[Math.Min(j + 1, n - 1)] - p[Math.Max(j - 1, 0)]).Unit; V nn = V.Cross(d, side).Unit; double q = w * prof(j / (double)(n - 1));
      for (int i = 0; i < 5; i++) { double s = i / 2.0 - 1; g[i, j] = p[j] + side * (s * q) + nn * (cup * q * s * s); } }
    Grid(m, tile, g);
  }
  public void Lathe(int m, int tile, V b, V axis, int sides, params double[] ry) {
    axis = axis.Unit; V s = Perp(axis), q = V.Cross(axis, s); int n = ry.Length / 2; var g = new V[sides + 1, n];
    for (int j = 0; j < n; j++) { for (int i = 0; i <= sides; i++) { double a = 2 * Math.PI * i / sides; g[i, j] = b + axis * ry[2 * j + 1] + s * (ry[2 * j] * Math.Cos(a)) + q * (ry[2 * j] * Math.Sin(a)); } g[sides, j] = g[0, j]; }
    Grid(m, tile, g);
  }
  public void Ball(int m, int tile, V c, double r, double squash, V axis, int sides) {
    int n = Math.Max(4, sides / 2 + 1); var ry = new double[2 * n];
    for (int j = 0; j < n; j++) { double a = Math.PI * j / (n - 1); ry[2 * j] = j == 0 || j == n - 1 ? 0 : r * Math.Sin(a); ry[2 * j + 1] = -r * squash * Math.Cos(a); }
    Lathe(m, tile, c, axis, sides, ry);
  }
  public void Ring(int m, int tile, V c, V axis, double r, double t, int sides) {
    axis = axis.Unit; V s = Perp(axis), q = V.Cross(axis, s); var g = new V[sides + 1, 9];
    for (int i = 0; i <= sides; i++) { double a = 2 * Math.PI * (i % sides) / sides; V d = s * Math.Cos(a) + q * Math.Sin(a);
      for (int j = 0; j < 9; j++) { double b = 2 * Math.PI * (j % 8) / 8; g[i, j] = c + d * (r + t * Math.Cos(b)) + axis * (t * Math.Sin(b)); } }
    Grid(m, tile, g);
  }
  public void Crystal(int m, int tile, V b, V axis, double len, double r, int sides) {
    axis = axis.Unit; V s = Perp(axis), q = V.Cross(axis, s); double tw = Rnd(0, 1); V top = b + axis * len;
    for (int i = 0; i < sides; i++) { double a0 = tw + 2 * Math.PI * i / sides, a1 = tw + 2 * Math.PI * (i + 1) / sides; V d0 = s * Math.Cos(a0) + q * Math.Sin(a0), d1 = s * Math.Cos(a1) + q * Math.Sin(a1);
      V p0 = b + d0 * (r * 0.8), p1 = b + d1 * (r * 0.8), h0 = b + axis * (len * 0.7) + d0 * r, h1 = b + axis * (len * 0.7) + d1 * r;
      Tri(m, tile, p0, p1, h1, 0, 0, 1, 0, 1, .7); Tri(m, tile, p0, h1, h0, 0, 0, 1, .7, 0, .7); Tri(m, tile, h0, h1, top, 0, .7, 1, .7, .5, 1); }
  }
  // Flat outline in the XY plane raised to a ridge in the middle, both sides (stars, gems, feathers, plus signs).
  public void Facet(int m, int tile, V c, double depth, double rim, double[] xy) {
    int n = xy.Length / 2; for (int f = -1; f <= 1; f += 2) for (int i = 0; i < n; i++) { int k = (i + 1) % n;
      V a = c + new V(xy[2 * i], xy[2 * i + 1], f * rim), b = c + new V(xy[2 * k], xy[2 * k + 1], f * rim), t = c + new V(0, 0, f * depth);
      if (f > 0) Tri(m, tile, a, b, t, 0, .2, 1, .2, .5, 1); else Tri(m, tile, b, a, t, 0, .2, 1, .2, .5, 1);
      if (f > 0 && rim > 0) { V a2 = a - new V(0, 0, 2 * rim), b2 = b - new V(0, 0, 2 * rim); Tri(m, tile, a, a2, b2, 0, 0, 0, .2, 1, .2); Tri(m, tile, a, b2, b, 0, 0, 1, .2, 1, 0); } }
  }
  public void Box(int m, int tile, V c, double hx, double hy, double hz) {
    Func<int, int, int, V> p = delegate (int a, int b, int d) { return c + new V(a * hx, b * hy, d * hz); };
    V[][] f = { new[] { p(-1,-1,1), p(1,-1,1), p(1,1,1), p(-1,1,1) }, new[] { p(1,-1,-1), p(-1,-1,-1), p(-1,1,-1), p(1,1,-1) }, new[] { p(1,-1,1), p(1,-1,-1), p(1,1,-1), p(1,1,1) },
                new[] { p(-1,-1,-1), p(-1,-1,1), p(-1,1,1), p(-1,1,-1) }, new[] { p(-1,1,1), p(1,1,1), p(1,1,-1), p(-1,1,-1) }, new[] { p(-1,-1,-1), p(1,-1,-1), p(1,-1,1), p(-1,-1,1) } };
    foreach (var q in f) { Tri(m, tile, q[0], q[1], q[2], 0, 0, 1, 0, 1, 1); Tri(m, tile, q[0], q[2], q[3], 0, 0, 1, 1, 0, 1); }
  }

  byte[] Png() {
    const int S = 256, H = 64; var b = new Bitmap(S, S, System.Drawing.Imaging.PixelFormat.Format24bppRgb);
    for (int y = 0; y < S; y++) for (int x = 0; x < S; x++) { var f = Tile[y / H * 4 + x / H]; if (f == null) { b.SetPixel(x, y, Color.Gray); continue; }
      double u = (x % H / (double)(H - 1) - 0.07) / 0.86, v = (y % H / (double)(H - 1) - 0.07) / 0.86; var c = f(Math.Max(0, Math.Min(1, u)), Math.Max(0, Math.Min(1, v))); var o = new int[3];
      for (int k = 0; k < 3; k++) o[k] = (int)(255 * Math.Pow(Math.Max(0, Math.Min(1, c[k])), 1.9));      // the lit shader lifts by 1/2.2
      b.SetPixel(x, y, Color.FromArgb(o[0], o[1], o[2])); }
    var ms = new MemoryStream(); b.Save(ms, System.Drawing.Imaging.ImageFormat.Png); return ms.ToArray();
  }
  public string Save(string dir, string name) {
    var bin = new MemoryStream(); var views = new List<string>(); var acc = new List<string>(); var prim = new List<string>(); int tris = 0; var ci = CultureInfo.InvariantCulture;
    Func<byte[], int> view = delegate (byte[] d) { while (bin.Length % 4 != 0) bin.WriteByte(0); views.Add("{\"buffer\":0,\"byteOffset\":" + bin.Length + ",\"byteLength\":" + d.Length + "}"); bin.Write(d, 0, d.Length); return views.Count - 1; };
    for (int m = 0; m < 2; m++) { if (I[m].Count == 0) continue; int n = P[m].Count / 3; tris += I[m].Count / 3; int a0 = acc.Count; double[] lo = { 1e9, 1e9, 1e9 }, hi = { -1e9, -1e9, -1e9 };
      for (int i = 0; i < P[m].Count; i++) { lo[i % 3] = Math.Min(lo[i % 3], P[m][i]); hi[i % 3] = Math.Max(hi[i % 3], P[m][i]); }
      foreach (var l in new[] { P[m], N[m], T[m] }) { var raw = new byte[l.Count * 4]; Buffer.BlockCopy(l.ToArray(), 0, raw, 0, raw.Length); int w = view(raw);
        acc.Add("{\"bufferView\":" + w + ",\"componentType\":5126,\"count\":" + n + ",\"type\":\"" + (l == T[m] ? "VEC2" : "VEC3") + "\"" + (l == P[m] ? String.Format(ci, ",\"min\":[{0:R},{1:R},{2:R}],\"max\":[{3:R},{4:R},{5:R}]", lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]) : "") + "}"); }
      if (n > 65535) throw new Exception(name + ": too many vertices"); var us = new ushort[I[m].Count]; for (int i = 0; i < us.Length; i++) us[i] = (ushort)I[m][i]; var ib = new byte[us.Length * 2]; Buffer.BlockCopy(us, 0, ib, 0, ib.Length); int iv = view(ib);
      acc.Add("{\"bufferView\":" + iv + ",\"componentType\":5123,\"count\":" + us.Length + ",\"type\":\"SCALAR\"}");
      prim.Add("{\"attributes\":{\"POSITION\":" + a0 + ",\"NORMAL\":" + (a0 + 1) + ",\"TEXCOORD_0\":" + (a0 + 2) + "},\"indices\":" + (a0 + 3) + ",\"material\":" + m + "}"); }
    int img = view(Png()); while (bin.Length % 4 != 0) bin.WriteByte(0);
    Func<string, string, string> mat = delegate (string nm, string ex) { return "{\"name\":\"" + nm + "\",\"doubleSided\":true," + ex + "\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":0},\"metallicFactor\":0}}"; };
    string js = "{\"asset\":{\"version\":\"2.0\",\"generator\":\"gen_collectible_meshes.ps1\",\"extras\":{\"oz_filter\":\"trilinear\"}},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],\"nodes\":[{\"name\":\"" + name + "\",\"mesh\":0}],\"meshes\":[{\"primitives\":[" + String.Join(",", prim) + "]}],\"materials\":["
      + mat("lit", "") + "," + mat("glow", "\"extras\":{\"oz_glow\":" + Glow.ToString(ci) + "},") + "],\"textures\":[{\"source\":0}],\"images\":[{\"mimeType\":\"image/png\",\"bufferView\":" + img + "}],\"accessors\":[" + String.Join(",", acc) + "],\"bufferViews\":[" + String.Join(",", views) + "],\"buffers\":[{\"byteLength\":" + bin.Length + "}]}";
    while (Encoding.UTF8.GetByteCount(js) % 4 != 0) js += " "; var jb = Encoding.UTF8.GetBytes(js);
    using (var w = new BinaryWriter(File.Create(System.IO.Path.Combine(dir, name + ".glb")))) { w.Write(0x46546C67); w.Write(2); w.Write(28 + jb.Length + (int)bin.Length); w.Write(jb.Length); w.Write(0x4E4F534A); w.Write(jb); w.Write((int)bin.Length); w.Write(0x004E4942); w.Write(bin.ToArray()); }
    return String.Format("{0,-16} {1,5} tris", name, tris);
  }
}

public static class Kit {
  static double Hash(int x, int y) { int n = x * 374761393 + y * 668265263; n = (n ^ (n >> 13)) * 1274126177; return ((n ^ (n >> 16)) & 0xffff) / 65535.0; }
  static double Noise(double x, double y) { int i = (int)Math.Floor(x), j = (int)Math.Floor(y); double u = x - i, v = y - j; u = u * u * (3 - 2 * u); v = v * v * (3 - 2 * v);
    return (Hash(i, j) * (1 - u) + Hash(i + 1, j) * u) * (1 - v) + (Hash(i, j + 1) * (1 - u) + Hash(i + 1, j + 1) * u) * v; }
  static double Fbm(double x, double y) { return Noise(x, y) * .55 + Noise(x * 2.1 + 7, y * 2.1) * .3 + Noise(x * 4.3, y * 4.3 + 3) * .15; }
  static double[] C(int hex) { return new[] { (hex >> 16 & 255) / 255.0, (hex >> 8 & 255) / 255.0, (hex & 255) / 255.0 }; }
  static double[] Mix(double[] a, double[] b, double t) { t = Math.Max(0, Math.Min(1, t)); return new[] { a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t }; }
  static double[] Mul(double[] a, double s) { return new[] { a[0] * s, a[1] * s, a[2] * s }; }
  static double[] Ramp(double t, double[][] c) { t = Math.Max(0, Math.Min(0.9999, t)) * (c.Length - 1); int i = (int)t; return Mix(c[i], c[i + 1], t - i); }
  // painters: u across, v from base (0) to tip (1)
  static Func<double, double, double[]> Leaf(double veins, params int[] cols) { var c = Array.ConvertAll<int, double[]>(cols, C);
    return delegate (double u, double v) { double s = Math.Abs(u - .5) * 2, f = Math.Abs(Math.Sin((v * 9 - s * 3.2) * Math.PI)); var k = Ramp(v * .8 + .2 * Fbm(u * 6, v * 6), c);
      k = Mul(k, .82 + .22 * Fbm(u * 14, v * 7)); if (veins > 0) { k = Mix(k, C(0xffffff), veins * .5 * Math.Pow(1 - f, 6) * (1 - s * .5)); k = Mix(k, Mul(k, 1.7), veins * Math.Max(0, 1 - s * 12)); } return Mul(k, 1 - .3 * Math.Pow(s, 8)); }; }
  static Func<double, double, double[]> Fibre(double freq, params int[] cols) { var c = Array.ConvertAll<int, double[]>(cols, C);
    return delegate (double u, double v) { return Mul(Ramp(v, c), .7 + .5 * Fbm(u * freq, v * freq * .25)); }; }
  static Func<double, double, double[]> Rough(double freq, params int[] cols) { var c = Array.ConvertAll<int, double[]>(cols, C);
    return delegate (double u, double v) { return Mul(Ramp(Fbm(u * freq, v * freq) * 1.5 - .25, c), .85 + .25 * Fbm(u * freq * 3, v * freq * 3)); }; }

  static double Sharp(double t) { return Math.Pow(Math.Sin(Math.PI * Math.Pow(t, .75)), .8) * .97 + .03 * (1 - t); }
  static double Jag(double t) { double s = t * 5 % 1; return Sharp(t) * (.45 + .65 * s); }
  static V Dir(double a) { return new V(Math.Cos(a), 0, Math.Sin(a)); }
  static readonly V Up = new V(0, 1, 0);
  static void Leaves(Mesh m, int tile, V b, int n, double len, double w, double rise, Func<double, double> prof, double droop) {
    double a0 = m.Rnd(0, 6); for (int k = 0; k < n; k++) { double a = a0 + 2 * Math.PI * k / n + m.Rnd(-.25, .25), l = len * m.Rnd(.8, 1.15); V d = Dir(a), s = V.Cross(d, Up).Unit;
      m.Blade(0, tile, Mesh.Path(15, b, b + d * (l * .4) + Up * (l * rise), b + d * (l * .85) + Up * (l * rise * 1.1), b + d * (l * 1.05) + Up * (l * (rise - droop))), s, w * l, prof, .35); } }

  static void Lily(Mesh m, V c, V ax, double L) { ax = ax.Unit; V s = V.Cross(ax, new V(.3, .1, 1)).Unit, q = V.Cross(ax, s);
    for (int k = 0; k < 6; k++) { double a = Math.PI * k / 3, l = L * (k % 2 == 0 ? 1 : .93), lift = k % 2 == 0 ? .02 : -.01; V d = s * Math.Cos(a) + q * Math.Sin(a), sd = V.Cross(ax, d);
      m.Blade(1, 0, Mesh.Path(12, c + d * (.05 * l), c + d * (.2 * l) + ax * (.34 * l + lift), c + d * (.62 * l) + ax * (.56 * l + lift), c + d * (l * .98) + ax * (.42 * l), c + d * (l * 1.06) + ax * (.2 * l)), sd, .27 * l, Sharp, .32); }
    for (int k = 0; k < 6; k++) { double a = Math.PI * (k + .5) / 3; V d = s * Math.Cos(a) + q * Math.Sin(a), e = c + d * (.24 * L) + ax * (.88 * L); m.Tube(1, 4, Mesh.Path(6, c + ax * (.1 * L), c + d * (.07 * L) + ax * (.55 * L), e), delegate (double t) { return .012 * L / .4; }, 4); m.Ball(1, 5, e, .034 * L / .4, 1.5, d, 6); }
    m.Tube(1, 4, Mesh.Path(5, c, c + ax * L), delegate (double t) { return .016 * L / .4; }, 5); m.Ball(1, 5, c + ax * L, .035 * L / .4, .8, ax, 6);
    m.Lathe(0, 2, c - ax * (.12 * L), ax, 8, .03 * L, 0, .13 * L, .12 * L, .17 * L, .3 * L); }
  public static Mesh SunTouchedGlory() { var m = new Mesh(7); m.Glow = .4; m.Tile[0] = Leaf(.5, 0xd9853a, 0xf3bd6a, 0xffdfa6, 0xffeccb); m.Tile[1] = Leaf(.45, 0x4a3018, 0x8a6430, 0xb08a48); m.Tile[2] = Fibre(9, 0x4a3218, 0x7c5c2c, 0x94743a); m.Tile[4] = Fibre(4, 0xffd070, 0xfff0a8); m.Tile[5] = Rough(4, 0xe08820, 0xffd860);
    V top = new V(.12, .98, .1); m.Tube(0, 2, Mesh.Path(12, new V(0, -.05, 0), new V(-.06, .35, -.03), new V(.02, .72, .02), top), delegate (double t) { return .045 - .02 * t; }, 7); Lily(m, top, new V(.35, 1, .45), .46);
    V b2 = new V(-.3, .74, -.12); m.Tube(0, 2, Mesh.Path(8, new V(-.05, .32, -.03), new V(-.2, .5, -.08), b2), delegate (double t) { return .028 - .01 * t; }, 6); Lily(m, b2, new V(-.8, .8, -.2), .32);
    V b3 = new V(.27, .66, -.22); m.Tube(0, 2, Mesh.Path(8, new V(-.03, .42, -.02), new V(.12, .52, -.12), b3), delegate (double t) { return .022 - .008 * t; }, 6); m.Ball(1, 0, b3 + new V(.03, .08, -.03), .06, 2, new V(.3, 1, -.3), 8);
    Leaves(m, 1, new V(0, .03, 0), 6, .62, .19, .5, Sharp, .55); Leaves(m, 1, new V(-.04, .3, -.02), 3, .4, .2, .5, Sharp, .4); return m; }

  public static Mesh VoidThistle() { var m = new Mesh(23); m.Glow = .45; m.Tile[0] = Leaf(0, 0x5a1c94, 0xa63ee0, 0xe58cff, 0xffd0ff); m.Tile[1] = Leaf(.5, 0x2a2a48, 0x4c3f78, 0x7a4fb0); m.Tile[2] = Fibre(9, 0x2c2a3c, 0x4b4468, 0x5e4c84); m.Tile[3] = Leaf(.6, 0x3a3478, 0x6a56c0, 0xb48cf0); m.Tile[4] = Fibre(4, 0xc46cf0, 0xffc8ff); m.Tile[5] = Rough(4, 0xf0a0ff, 0xffffff);
    Action<V, V, double> head = delegate (V c, V ax, double L) { ax = ax.Unit; V s = V.Cross(ax, new V(.2, .1, 1)).Unit, q = V.Cross(ax, s); m.Ball(0, 1, c, .17 * L, 1, ax, 10);
      for (int k = 0; k < 84; k++) { double f = (k + .5) / 84, th = Math.Acos(1 - f * 1.05), a = k * 2.39996; V d = ax * Math.Cos(th) + (s * Math.Cos(a) + q * Math.Sin(a)) * Math.Sin(th), sd = V.Cross(d, ax + d * .1 + s * .05).Unit; double l = L * m.Rnd(.36, .46);
        m.Blade(1, 0, new[] { c + d * (.1 * L), c + d * (l * .6) + ax * (.03 * L), c + d * l + ax * (.08 * L) }, sd, .034 * L, delegate (double t) { return 1 - t * .95; }, .4); }
      for (int k = 0; k < 10; k++) { double a = 2 * Math.PI * k / 10; V d = s * Math.Cos(a) + q * Math.Sin(a), sd = V.Cross(ax, d); double l = L * (k % 2 == 0 ? .62 : .48); m.Blade(0, 3, Mesh.Path(12, c - ax * (.1 * L), c + d * (.35 * l) - ax * (.1 * L), c + d * l + ax * ((k % 2 == 0 ? .02 : -.14) * L)), sd, .17 * L, Jag, .3); }
      for (int k = 0; k < 9; k++) { double a = k * 2.4, r = m.Rnd(.12, .34); V d = s * Math.Cos(a) + q * Math.Sin(a), e = c + ax * (L * m.Rnd(.56, .7)) + d * (r * L * 1.3); m.Tube(1, 4, Mesh.Path(5, c + ax * (.2 * L), c + ax * (.45 * L) + d * (r * L * .7), e), delegate (double t) { return .006; }, 3); m.Ball(1, 5, e, .017, 1, ax, 5); } };
    V top = new V(.06, .86, .04); m.Tube(0, 2, Mesh.Path(10, new V(0, -.05, 0), new V(.05, .35, 0), top), delegate (double t) { return .045 - .012 * t; }, 7); head(top + new V(0, .06, 0), new V(.15, 1, .2), .72);
    V b = new V(-.3, .6, .1); m.Tube(0, 2, Mesh.Path(8, new V(.04, .28, 0), new V(-.16, .42, .05), b), delegate (double t) { return .028 - .008 * t; }, 6); head(b + new V(-.02, .03, 0), new V(-.5, 1, .1), .42);
    Leaves(m, 1, new V(0, .03, 0), 6, .66, .2, .42, Jag, .35); Leaves(m, 1, new V(.04, .38, 0), 4, .36, .22, .5, Jag, .3); return m; }

  public static Mesh Scarweed() { var m = new Mesh(5); m.Glow = .5; m.Tile[0] = Fibre(7, 0x246020, 0x44b834, 0x96ff5c); m.Tile[1] = Leaf(.6, 0x1c4a20, 0x2f8a30, 0x6ad848); m.Tile[2] = Fibre(3, 0x4fae38, 0xd8ff90); m.Tile[3] = Fibre(9, 0x4a4020, 0x6a6030);
    for (int k = 0; k < 9; k++) { double a = 2 * Math.PI * k / 9 + m.Rnd(-.3, .3), len = m.Rnd(1.5, 2.3), hd = m.Rnd(1.15, 1.45), turn = m.Rnd(7.5, 9.5), r0 = m.Rnd(.036, .05); V d = Dir(a), p = d * .06 - Up * .05; int n = 36; var pts = new V[n + 1];
      for (int i = 0; i <= n; i++) { pts[i] = p; double t = i / (double)n; double h = hd - turn * Math.Pow(t, 3.4); double st = len / n * (1 - .72 * t); p = p + (d * Math.Cos(h) + Up * Math.Sin(h)) * st; }
      m.Tube(1, 0, pts, delegate (double t) { return r0 * (1 - .8 * t) + .004; }, 6); V sd = V.Cross(d, Up);
      for (int i = 5; i < 30; i += 2) { V tn = (pts[i + 1] - pts[i - 1]).Unit, o = (i % 4 == 1 ? sd : i % 4 == 3 ? sd * -1 : V.Cross(tn, sd)); m.Lathe(1, 2, pts[i], o * .9 + tn * .5, 4, .014, 0, 0, .085 * (1 - .5 * i / n)); } }
    Leaves(m, 1, new V(0, .02, 0), 6, .6, .16, .8, Jag, .15); m.Ring(0, 3, new V(0, .1, 0), new V(.1, 1, .1), .1, .025, 12); return m; }

  static void Shroom(Mesh m, V b, V lean, double h, double r) { V top = b + new V(lean.x, h, lean.z); V ax = (new V(lean.x * .6, h, lean.z * .6)).Unit;
    m.Tube(0, 1, Mesh.Path(8, b - Up * .04, b + new V(lean.x * .15, h * .45, lean.z * .15), top), delegate (double t) { return r * (.24 - .1 * Math.Sin(t * Math.PI) - .04 * t); }, 8);
    m.Lathe(0, 3, top - ax * (.42 * r), ax, 9, .3 * r, -.12 * r, .2 * r, .02 * r, .14 * r, .1 * r);                                     // skirt
    m.Lathe(1, 0, top, ax, 14, r * .96, -.2 * r, r, -.08 * r, r * .93, .14 * r, r * .74, .36 * r, r * .45, .54 * r, r * .2, .62 * r, 0, .64 * r); m.Lathe(1, 2, top, ax, 14, r * .1, .02 * r, r * .6, -.04 * r, r * .96, -.2 * r);
    V s = V.Cross(ax, new V(.2, 0, 1)).Unit, q = V.Cross(ax, s); for (int k = 0; k < 9; k++) { double a = k * 2.4, f = .25 + .6 * k / 9; double hh = .64 * Math.Sqrt(1 - f * f * .85); V d = s * Math.Cos(a) + q * Math.Sin(a); m.Ball(1, 4, top + d * (r * f) + ax * (hh * r * .98), r * m.Rnd(.06, .11), .4, d * f + ax * (1 - f * .6), 6); } }
  public static Mesh GroveCaps() { var m = new Mesh(9); m.Glow = .4; m.Tile[0] = Leaf(0, 0x0f5a60, 0x1fa0a0, 0x44d4cc, 0x6cecdc); m.Tile[1] = Fibre(9, 0x5c6a52, 0x9aa88c, 0xc2ccb0); m.Tile[2] = delegate (double u, double v) { return Mul(Mix(C(0x2c8c88), C(0x9cfff0), v), .65 + .35 * Math.Abs(Math.Sin(u * Math.PI * 16))); }; m.Tile[3] = Fibre(8, 0xa8b49c, 0xd8dcc4); m.Tile[4] = Rough(3, 0xa8fff4, 0xf0fffc); m.Tile[5] = Rough(6, 0x26401c, 0x4a6a28, 0x74903c); m.Tile[6] = Leaf(.3, 0x2a4a1c, 0x5a8a30, 0x8cb848);
    Shroom(m, new V(0, .04, 0), new V(.05, 0, -.05), .82, .4); Shroom(m, new V(.2, .03, .08), new V(.22, 0, .1), .54, .25); Shroom(m, new V(-.2, .03, .1), new V(-.2, 0, .12), .4, .22); Shroom(m, new V(.02, .03, .27), new V(.02, 0, .12), .2, .12); Shroom(m, new V(-.14, .03, -.24), new V(-.1, 0, -.12), .3, .15); Shroom(m, new V(.28, .02, -.16), new V(.08, 0, -.05), .18, .1);
    m.Ball(0, 5, new V(0, -.03, 0), .44, .25, Up, 12); for (int k = 0; k < 16; k++) { double a = k * 2.4, r = m.Rnd(.25, .42); V b = Dir(a) * r; m.Blade(0, 6, Mesh.Path(4, b, b + Dir(a) * .04 + Up * .12, b + Dir(a) * .13 + Up * m.Rnd(.16, .26)), V.Cross(Dir(a), Up), .025, delegate (double t) { return 1 - t * .95; }, .3); } return m; }

  static void Coral(Mesh m, V b, V d, double len, double r, int depth) { V e = b + d.Unit * len, w = new V(m.Rnd(-.15, .15), m.Rnd(0, .15), m.Rnd(-.15, .15)) * len; m.Tube(0, 0, Mesh.Path(4, b, (b + e) * .5 + w, e), delegate (double t) { return r * (1 - .25 * t); }, 4);
    if (depth == 0) { m.Ball(1, 1, e, r * 1.15, 1, d, 5); return; } V s = V.Cross(d, new V(m.Rnd(-1, 1), .3, m.Rnd(-1, 1))).Unit; Coral(m, e, d.Unit + s * m.Rnd(.45, .75), len * .72, r * .74, depth - 1); Coral(m, e, d.Unit - s * m.Rnd(.45, .75) + Up * .15, len * .68, r * .74, depth - 1); }
  public static Mesh ChoirLichen() { var m = new Mesh(31); m.Glow = .25; m.Tile[0] = Rough(7, 0x7c9484, 0xa8c0a8, 0xd4e4cc); m.Tile[1] = Rough(4, 0xc8dcc0, 0xf0ffe4); m.Tile[2] = Fibre(12, 0x2c241c, 0x544636, 0x342a20); m.Tile[3] = delegate (double u, double v) { return Mul(Mix(C(0x6a6448), C(0xe4e0c0), .5 + .5 * Math.Sin(v * 16)), .8 + .3 * Fbm(u * 8, v * 8)); }; m.Tile[4] = Rough(6, 0x3c4a1c, 0x74803a, 0xa8a850); m.Tile[5] = Rough(5, 0x8c6c48, 0xc4a478);
    V a = new V(-.62, .1, -.12), b = new V(.62, .3, .12); V ax = (b - a).Unit; m.Tube(0, 2, Mesh.Path(12, a, new V(-.2, .16, .02), new V(.2, .24, -.03), b), delegate (double t) { return .19 - .05 * t + .018 * Math.Sin(t * 23); }, 10); m.Lathe(0, 5, a + ax * .01, ax * -1, 10, .19, 0, 0, .01); m.Lathe(0, 5, b - ax * .01, ax, 10, .13, 0, 0, .02);
    m.Tube(0, 2, Mesh.Path(5, new V(.25, .28, 0), new V(.36, .5, -.1), new V(.5, .64, -.14)), delegate (double t) { return .06 * (1 - .7 * t); }, 6);
    double[] at = { -.42, -.2, .05, .3, .46 }; double[] sz = { .2, .26, .21, .17, .15 }; for (int k = 0; k < 5; k++) for (int j = 0; j < 3; j++) { double x = at[k] + m.Rnd(-.05, .05); Coral(m, new V(x, .27 + .14 * x, m.Rnd(-.08, .1)), new V(m.Rnd(-.6, .6), 1, m.Rnd(-.7, .7)), sz[k] * m.Rnd(.8, 1.1), .028, 2); }
    double[] sx = { -.3, -.02, .22 }; for (int k = 0; k < 3; k++) { double r = .2 - .035 * k, y = .16 + .06 * k; var g = new V[13, 5]; for (int i = 0; i < 13; i++) for (int j = 0; j < 5; j++) { double t = Math.PI * i / 12, q = r * j / 4.0; g[i, j] = new V(sx[k] + q * Math.Cos(t), y + .02 * Math.Sin(j * 1.4) + (j == 4 ? -.02 : .01), .13 + q * Math.Sin(t) * (1 + .1 * Math.Sin(i * 2.3))); } m.Grid(0, 3, g); }
    for (int k = 0; k < 9; k++) { double x = m.Rnd(-.5, .5); m.Ball(0, 4, new V(x, .24 + .15 * x, m.Rnd(-.1, .12)), m.Rnd(.06, .12), .5, Up, 7); } return m; }

  public static Mesh LumenLotus() { var m = new Mesh(3); m.Glow = .45; m.Tile[0] = Leaf(.45, 0x3cc878, 0x38d4b0, 0x48c0e4, 0x9ce8ff); m.Tile[1] = delegate (double u, double v) { double f = Math.Abs(Math.Sin(u * Math.PI * 9)); return Mul(Mix(C(0x1c5c44), C(0x3ca070), v), .75 + .25 * f + .2 * Fbm(u * 12, v * 5)); }; m.Tile[2] = Rough(9, 0x90d040, 0xe8ff90); m.Tile[3] = Fibre(4, 0xb0f070, 0xffffb0);
    V c = new V(0, .16, 0); int[] n = { 9, 8, 6 }; double[] L = { .6, .5, .38 }, el = { .28, .75, 1.15 }; for (int r = 0; r < 3; r++) for (int k = 0; k < n[r]; k++) { double a = 2 * Math.PI * (k + r * .5) / n[r]; V d = Dir(a), t = d * Math.Cos(el[r]) + Up * Math.Sin(el[r]); m.Blade(1, 0, Mesh.Path(10, c + d * .05, c + d * (.1 + .3 * L[r]) + t * (.2 * L[r]) - Up * .02, c + t * (L[r] * .8) + d * .12, c + t * L[r] + d * .08 + Up * (.08 * L[r])), V.Cross(d, Up), .26 * L[r] + .015, Sharp, -.4); }
    m.Lathe(1, 2, c, Up, 10, .05, 0, .1, .12, .1, .15, 0, .17); for (int k = 0; k < 18; k++) { double a = k * 2.4, r = .11 + .02 * (k % 3); V e = c + Dir(a) * (r + .03) + Up * (.17 + .02 * (k % 3)); m.Tube(1, 3, Mesh.Path(3, c + Dir(a) * .08, c + Dir(a) * r + Up * .1, e), delegate (double t) { return .007; }, 3); m.Ball(1, 2, e, .016, 1, Up, 5); }
    double[] px = { .52, -.48, -.05 }, pz = { .3, .34, -.58 }, pr = { .38, .33, .42 }; for (int k = 0; k < 3; k++) { var g = new V[21, 5]; double a0 = m.Rnd(0, 6); for (int i = 0; i < 21; i++) for (int j = 0; j < 5; j++) { double a = a0 + .18 + (2 * Math.PI - .36) * i / 20, q = pr[k] * j / 4.0; g[i, j] = new V(px[k], .06 + .012 * k, pz[k]) + Dir(a) * q + Up * (j == 4 ? .035 : 0); } m.Grid(0, 1, g); }
    m.Lathe(0, 1, new V(0, -.05, 0), Up, 8, .05, 0, .06, .2); return m; }

  public static Mesh MoteOfEssence() { var m = new Mesh(12); m.Glow = .9; m.Tile[0] = Rough(4, 0x2ca050, 0x70e070, 0xe4ffb0); m.Tile[1] = Fibre(3, 0x40b058, 0xd8f080, 0xf8e078); m.Tile[2] = Rough(3, 0xe0ff90, 0xffffff); m.Tile[3] = Leaf(0, 0x208a58, 0x50e0a0);
    V c = new V(0, .85, 0); m.Ball(1, 2, c, .11, 1, Up, 10); for (int k = 0; k < 10; k++) { double f = (k + .5) / 10, th = Math.Acos(1 - 2 * f), a = k * 2.39996; m.Crystal(1, 0, c, new V(Math.Sin(th) * Math.Cos(a), Math.Cos(th), Math.Sin(th) * Math.Sin(a)), m.Rnd(.17, .26), .05, 4); }
    for (int k = 0; k < 6; k++) { V ax = new V(m.Rnd(-1, 1), m.Rnd(.2, 1), m.Rnd(-1, 1)).Unit, s = V.Cross(ax, new V(.3, .2, 1)).Unit, q = V.Cross(ax, s); double a0 = m.Rnd(0, 6), r0 = m.Rnd(.3, .4), sw = m.Rnd(2.6, 4.2); var p = new V[25]; for (int i = 0; i < 25; i++) { double t = i / 24.0, a = a0 + sw * t, r = r0 * (.8 + .45 * t * t); p[i] = c + (s * Math.Cos(a) + q * Math.Sin(a)) * r + ax * (.12 * Math.Sin(t * 5)); } m.Tube(1, 1, p, delegate (double t) { return .024 * Math.Sin(Math.PI * Math.Min(1, t * .96 + .02)) + .001; }, 5); }
    for (int k = 0; k < 9; k++) m.Ball(1, 2, c + new V(m.Rnd(-.45, .45), m.Rnd(-.4, .45), m.Rnd(-.45, .45)), m.Rnd(.012, .026), 1, Up, 5); return m; }

  // ---- pickups --------------------------------------------------------------------------------------------------
  static double[] Star(int n, double r1, double r2) { var o = new double[n * 4]; for (int i = 0; i < 2 * n; i++) { double a = Math.PI / 2 + Math.PI * i / n, r = i % 2 == 0 ? r1 : r2; o[2 * i] = r * Math.Cos(a); o[2 * i + 1] = r * Math.Sin(a); } return o; }
  static double[] Plus(double r, double w) { return new[] { w, w, w, r, -w, r, -w, w, -r, w, -r, -w, -w, -w, -w, -r, w, -r, w, -w, r, -w, r, w }; }
  static double[] Gem(double w, double h) { return new[] { w, 0, 0, h, -w, 0, 0, -h }; }
  static void Wings(Mesh m, int tile, double x, double y, double z, double L) { for (int sd = -1; sd <= 1; sd += 2) for (int k = 0; k < 6; k++) { double a = 1.15 - k * .32, l = L * (1 - .11 * k), w = L * .105, ca = Math.Cos(a) * sd, sa = Math.Sin(a); double[] s = { 0, -.5, .35, -1, .8, -.8, 1, 0, .8, .7, .35, 1, 0, .5 }; var xy = new double[14]; for (int i = 0; i < 7; i++) { double p = (s[2 * i] - .5) * l, q = s[2 * i + 1] * w * sd; xy[2 * i] = p * ca - q * sa * sd * sd; xy[2 * i + 1] = p * sa + q * ca; }
      m.Facet(0, tile, new V(x * sd + l * .5 * ca, y + l * .5 * sa - k * .012, z - k * .006), .03, .008, xy); } }
  static Func<double, double, double[]> Gold() { return Leaf(0, 0x7a4a14, 0xc88c28, 0xffd868, 0xfff0a8); }

  static Mesh Flask(int seed, int[] liquid, bool tonic) { var m = new Mesh(seed); m.Glow = .45; m.Tile[0] = Rough(4, liquid[0], liquid[1], liquid[2]); m.Tile[1] = Leaf(0, 0x8ea4b4, 0xb8ccd8, 0xe4f0f8); m.Tile[2] = Gold(); m.Tile[3] = Rough(8, 0x6a3a1c, 0x9c6034, 0xb87c48); m.Tile[4] = Rough(2, 0xffffff, 0xffffff); m.Tile[5] = Rough(3, liquid[1], liquid[2], 0xffffff);
    var rl = new List<double>(); var rg = new List<double>(); double R = .25; double level = .15, neck;
    if (!tonic) { for (int j = 0; j <= 9; j++) { double y = -.98 + (level + .98) * j / 9; rl.Add(j == 0 ? 0 : R * Math.Sqrt(1 - y * y)); rl.Add(R * y); } for (int j = 0; j <= 6; j++) { double y = level + (.94 - level) * j / 6; rg.Add(R * Math.Sqrt(1 - y * y)); rg.Add(R * y); } neck = R * .94; }
    else { double[] a = { 0, -.25, .2, -.25, .24, -.22, .235, -.16, .17, .02 }, b = { .17, .02, .12, .14, .085, .22 }; rl.AddRange(a); rg.AddRange(b); neck = .22; }
    m.Lathe(1, 0, new V(0, 0, 0), Up, 16, rl.ToArray()); int nn = rl.Count; m.Lathe(1, 5, new V(0, rl[nn - 1] - .012, 0), Up, 16, 0, .012, rl[nn - 2] * 1.012, .012, rl[nn - 2] * 1.02, 0); m.Lathe(0, 1, new V(0, 0, 0), Up, 16, rg.ToArray());
    m.Lathe(0, 1, new V(0, neck - .01, 0), Up, 12, .085, 0, .075, .04, .075, .12); m.Ring(0, 2, new V(0, neck + .11, 0), Up, .082, .022, 14); m.Lathe(0, 3, new V(0, neck + .12, 0), Up, 10, .06, 0, .072, .08, .066, .095, 0, .1);
    m.Ball(0, 4, tonic ? new V(.09, .08, .1) : new V(.11, .13, .165), .022, .6, new V(.5, .5, 1), 7); if (tonic) { m.Ring(0, 2, new V(0, -.235, 0), Up, .215, .02, 18); m.Ring(0, 2, new V(0, .02, 0), Up, .168, .014, 18); } return m; }
  static void Emblem(Mesh m, bool plus, double z) { for (int f = -1; f <= 1; f += 2) m.Facet(0, plus ? 2 : 1, new V(0, -.05, f * z), .035, .018, plus ? Plus(.1, .036) : Gem(.055, .12)); }
  public static Mesh HealthVial() { var m = Flask(1, new[] { 0x8c0c14, 0xd81c28, 0xff5a50 }, false); Emblem(m, true, .235); return m; }
  public static Mesh ManaVial() { var m = Flask(2, new[] { 0x0c2c94, 0x1c60e0, 0x58b0ff }, false); Emblem(m, false, .235); return m; }
  public static Mesh ManaTonic() { var m = Flask(4, new[] { 0x0c4c94, 0x1ca0dc, 0x70f0ff }, true); Emblem(m, false, .19); return m; }

  public static Mesh Coin() { var m = new Mesh(1); m.Glow = .2; m.Tile[0] = Rough(5, 0xb07c20, 0xdcac3c, 0xf4d068); m.Tile[1] = Gold(); m.Tile[2] = Leaf(0, 0xa87828, 0xf0cc70, 0xfff4c0); V z = new V(0, 0, 1), o = new V(0, 0, 0);
    m.Lathe(0, 0, o, z, 28, 0, -.022, .24, -.022); m.Lathe(0, 0, o, z, 28, .24, .022, 0, .022); m.Lathe(0, 1, o, z, 28, .23, -.022, .245, -.04, .3, -.034, .312, 0, .3, .034, .245, .04, .23, .022);
    for (int f = -1; f <= 1; f += 2) { for (int k = 0; k < 18; k++) { double a = 2 * Math.PI * k / 18; m.Ball(0, 2, new V(.272 * Math.Cos(a), .272 * Math.Sin(a), .037 * f), .013, .7, z, 6); } m.Facet(0, 2, new V(0, 0, .022 * f), .03, .006, Gem(.034, .19)); Wings(m, 2, .035, -.05, .012 * f + .008, .19); } return m; }
  public static Mesh Powerup() { var m = new Mesh(1); m.Glow = .35; m.Tile[0] = Rough(5, 0xa02c10, 0xe0501c, 0xff8040); m.Tile[1] = Gold(); m.Tile[2] = Leaf(0, 0x8c6c40, 0xe4cc98, 0xfff8dc); m.Tile[3] = Leaf(0, 0xe0c070, 0xfff0b8, 0xffffff); V z = new V(0, 0, 1), o = new V(0, 0, 0);
    m.Lathe(1, 0, o, z, 22, 0, -.05, .1, -.045, .2, -.02); m.Lathe(1, 0, o, z, 22, .2, .02, .1, .045, 0, .05); m.Ring(0, 1, o, z, .21, .034, 26); for (int f = -1; f <= 1; f += 2) m.Facet(1, 3, new V(0, 0, .04 * f), .05, .012, Star(5, .155, .068)); Wings(m, 2, .2, -.06, 0, .36); return m; }
  public static Mesh EnergyCrystal() { var m = new Mesh(8); m.Glow = .55; m.Tile[0] = Leaf(0, 0x4a1490, 0x8c34d8, 0xc070ff, 0xf0d0ff); m.Tile[1] = Rough(6, 0x3c3a40, 0x625e66, 0x8a848c); V b = new V(0, -.3, 0);
    m.Crystal(1, 0, b, new V(.03, 1, 0), .66, .105, 6); double[] a = { .4, 1.9, 2.9, 4.1, 5.3 }, l = { .42, .3, .45, .32, .26 }; for (int k = 0; k < 5; k++) m.Crystal(1, 0, b + Dir(a[k]) * .1, Dir(a[k]) * .62 + Up, l[k], .062, 6); for (int k = 0; k < 5; k++) m.Crystal(1, 0, b + Dir(k * 1.3) * .19, Dir(k * 1.3) * .5 + Up, .15, .032, 5);
    for (int k = 0; k < 9; k++) { double t = k * .7; m.Ball(0, 1, b + Dir(t) * .14 - Up * .02, m.Rnd(.09, .13), .6, new V(m.Rnd(-.4, .4), 1, m.Rnd(-.4, .4)), 6); } return m; }
  public static Mesh Key() { var m = new Mesh(1); m.Glow = .2; m.Tile[0] = Leaf(0, 0x586c68, 0x9cb4ac, 0xdcece4); m.Tile[1] = Rough(6, 0x788c86, 0xa4bab2, 0xccdcd4); m.Tile[2] = Rough(2, 0x101414, 0x182020); m.Tile[3] = Gold(); V z = new V(0, 0, 1), c = new V(0, .17, 0);
    m.Lathe(0, 1, c, z, 22, 0, -.03, .13, -.03, .15, 0, .13, .03, 0, .03); m.Ring(0, 0, c, z, .135, .026, 24); for (int f = -1; f <= 1; f += 2) { m.Lathe(0, 2, c + new V(0, .02, .031 * f), z, 12, .036, 0, 0, .001); m.Box(0, 2, c + new V(0, -.035, .031 * f), .016, .045, .001); }
    m.Tube(0, 1, new[] { new V(0, .04, 0), new V(0, -.15, 0), new V(0, -.36, 0) }, delegate (double t) { return .032; }, 10); m.Ball(0, 0, new V(0, -.36, 0), .036, .8, Up, 8); m.Ring(0, 3, new V(0, .015, 0), Up, .042, .018, 12); m.Ring(0, 3, new V(0, -.05, 0), Up, .034, .012, 12);
    m.Box(0, 1, new V(.085, -.32, 0), .06, .025, .016); m.Box(0, 1, new V(.07, -.235, 0), .045, .022, .016); m.Box(0, 1, new V(.128, -.295, 0), .017, .025, .016); Wings(m, 0, .13, .13, 0, .25); return m; }
}
'@
foreach ($n in 'SunTouchedGlory','VoidThistle','Scarweed','GroveCaps','ChoirLichen','LumenLotus','MoteOfEssence','HealthVial','ManaVial','ManaTonic','Coin','Powerup','EnergyCrystal','Key') {
    [Kit]::$n().Save($out, $n)
}
