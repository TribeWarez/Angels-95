# Bakes the distance stand-in pictures of the Silent Pines trees from the REAL near meshes:
#   oztex/spz98_oakimp_256.png    (cards 1.42 x wider / 1.13 x taller than the first painted ones)
#   oztex/spz98_gtreeimp_256.png
# The near tree is rasterised side-on onto the card's own plane, so shape, colour and size match when
# the engine swaps meshes at `loddist=`. Vines are left out (too thin to survive the distance).
# Run after gen_silentpines_zone.py has rewritten the spz_b_gtree batches:
#   powershell -ExecutionPolicy Bypass -File tools\bake_tree_impostors.ps1
$ErrorActionPreference = 'Stop'
$world = Join-Path (Split-Path $PSScriptRoot) 'GameData\Worlds\Sektor_01_SilentPines'
Add-Type -ReferencedAssemblies System.Drawing,System.Web.Extensions,Microsoft.CSharp,System.Core -TypeDefinition @'
using System; using System.Collections.Generic; using System.IO; using System.Text; using System.Drawing; using System.Web.Script.Serialization;
public class Prim { public string mat, tex, mode; public float[] p,n,t; public int[] i; public int pOff, posAcc; }
public class Card { public string mat,file; public double cx,cy,cz,ax,az,w,h; }
public static class Glb {
  public static List<Prim> Load(string f){ var b=File.ReadAllBytes(f); int jl=BitConverter.ToInt32(b,12); int bin=20+jl+8;
    var js=new JavaScriptSerializer(); js.MaxJsonLength=int.MaxValue; dynamic o=js.DeserializeObject(Encoding.UTF8.GetString(b,20,jl));
    var r=new List<Prim>();
    foreach(dynamic q in o["meshes"][0]["primitives"]){ var P=new Prim(); dynamic m=o["materials"][(int)q["material"]]; P.mat=m["name"]; P.mode=m["alphaMode"]; P.tex=m["extras"]["oz_tex"];
      P.posAcc=(int)q["attributes"]["POSITION"];
      P.p=F(o,b,bin,P.posAcc,3,out P.pOff); int d; P.n=F(o,b,bin,(int)q["attributes"]["NORMAL"],3,out d); P.t=F(o,b,bin,(int)q["attributes"]["TEXCOORD_0"],2,out d);
      dynamic a=o["accessors"][(int)q["indices"]]; dynamic v=o["bufferViews"][(int)a["bufferView"]]; int off=bin+(v.ContainsKey("byteOffset")?(int)v["byteOffset"]:0); int c=(int)a["count"]; int ct=(int)a["componentType"]; P.i=new int[c];
      for(int k=0;k<c;k++) P.i[k]=ct==5123?BitConverter.ToUInt16(b,off+2*k):BitConverter.ToInt32(b,off+4*k); r.Add(P);} return r; }
  static float[] F(dynamic o,byte[] b,int bin,int acc,int comp,out int off){ dynamic a=o["accessors"][acc]; dynamic v=o["bufferViews"][(int)a["bufferView"]]; off=bin+(v.ContainsKey("byteOffset")?(int)v["byteOffset"]:0); int c=(int)a["count"]*comp; var r=new float[c]; Buffer.BlockCopy(b,off,r,0,c*4); return r; }
  public static List<Card> Cards(string lod){ var r=new List<Card>(); foreach(var P in Load(lod)){ if(P.mat!="i98oak"&&P.mat!="i98gtree") continue; for(int k=0;k<P.i.Length;k+=6){ int l=-1,q=-1,t=-1; for(int j=0;j<6;j++){ int v=P.i[k+j]; if(P.t[2*v+1]>0.5){ if(P.t[2*v]<0.5) l=v; else q=v; } else t=v; }
      var c=new Card(); c.mat=P.mat; c.file=lod; double dx=P.p[3*q]-P.p[3*l], dz=P.p[3*q+2]-P.p[3*l+2]; c.w=Math.Sqrt(dx*dx+dz*dz); c.ax=dx/c.w; c.az=dz/c.w; c.cx=(P.p[3*l]+P.p[3*q])/2; c.cz=(P.p[3*l+2]+P.p[3*q+2])/2; c.cy=P.p[3*l+1]; c.h=P.p[3*t+1]-c.cy;
      bool dup=false; foreach(var e in r) if(Math.Abs(e.cx-c.cx)+Math.Abs(e.cz-c.cz)+Math.Abs(e.cy-c.cy)<0.05) dup=true; if(!dup) r.Add(c);} } return r; }  public static int Near(Card c){ int n=0; foreach(var P in Load(c.file.Replace("_lod",""))) for(int k=0;k<P.p.Length;k+=3){ double x=P.p[k]-c.cx,z=P.p[k+2]-c.cz,y=P.p[k+1]-c.cy; if(x*x+z*z<c.w*c.w*0.3&&y>-3&&y<c.h*1.2) n++; } return n; }
}
public static class Bake {
  class T { public int w,h; public byte[] d; }
  static T Tex(string f){ using(var o=new Bitmap(f)) using(var b=new Bitmap(o.Width,o.Height,System.Drawing.Imaging.PixelFormat.Format32bppArgb)){ using(var g=Graphics.FromImage(b)){ g.CompositingMode=System.Drawing.Drawing2D.CompositingMode.SourceCopy; g.DrawImage(o,new Rectangle(0,0,o.Width,o.Height)); }
      var t=new T{w=b.Width,h=b.Height}; t.d=new byte[t.w*t.h*4]; var l=b.LockBits(new Rectangle(0,0,t.w,t.h),System.Drawing.Imaging.ImageLockMode.ReadOnly,b.PixelFormat); System.Runtime.InteropServices.Marshal.Copy(l.Scan0,t.d,0,t.d.Length); b.UnlockBits(l); return t; } }
  static double Lit(double nx,double ny,double nz){ double h=Math.Sqrt(nx*nx+nz*nz),s=0; for(int k=0;k<16;k++) s+=Math.Max(0,ny*0.624+h*0.777*Math.Cos(k*Math.PI/8)); return (0.2+1.25*s/16+0.18*Math.Max(0,ny))/1.16; }
  public static string Run(Card c,double w,double h,string world,string outPng){ const int N=256,S=4,R=N*S; var z=new double[R*R]; var col=new float[R*R*3]; for(int i=0;i<z.Length;i++) z[i]=1e9;
    foreach(var P in Glb.Load(c.file.Replace("_lod",""))){ if(P.mat=="v98vine"||P.tex==null) continue; var t=Tex(Path.Combine(world,P.tex.Replace('/','\\')));
      for(int k=0;k<P.i.Length;k+=3){ var X=new double[3]; var Y=new double[3]; var D=new double[3]; bool ok=true;
        for(int j=0;j<3;j++){ int v=P.i[k+j]; double x=P.p[3*v]-c.cx,q=P.p[3*v+2]-c.cz; if(Math.Abs(x)>w||Math.Abs(q)>w) ok=false; X[j]=((x*c.ax+q*c.az)/w+0.5)*R; D[j]=-x*c.az+q*c.ax; Y[j]=(1-(P.p[3*v+1]-c.cy)/h)*R; }
        if(!ok) continue; double A=(X[1]-X[0])*(Y[2]-Y[0])-(X[2]-X[0])*(Y[1]-Y[0]); if(Math.Abs(A)<1e-6) continue;
        int x0=Math.Max(0,(int)Math.Min(X[0],Math.Min(X[1],X[2]))),x1=Math.Min(R-1,(int)Math.Max(X[0],Math.Max(X[1],X[2]))+1),y0=Math.Max(0,(int)Math.Min(Y[0],Math.Min(Y[1],Y[2]))),y1=Math.Min(R-1,(int)Math.Max(Y[0],Math.Max(Y[1],Y[2]))+1);
        for(int y=y0;y<=y1;y++) for(int x=x0;x<=x1;x++){ double px=x+0.5,py=y+0.5; double b1=((px-X[0])*(Y[2]-Y[0])-(X[2]-X[0])*(py-Y[0]))/A,b2=((X[1]-X[0])*(py-Y[0])-(px-X[0])*(Y[1]-Y[0]))/A,b0=1-b1-b2; if(b0<0||b1<0||b2<0) continue;
          double d=b0*D[0]+b1*D[1]+b2*D[2]; int o=y*R+x; if(d>=z[o]) continue; int a=P.i[k],b=P.i[k+1],e=P.i[k+2];
          double u=b0*P.t[2*a]+b1*P.t[2*b]+b2*P.t[2*e],v=b0*P.t[2*a+1]+b1*P.t[2*b+1]+b2*P.t[2*e+1]; int tx=(int)((u-Math.Floor(u))*t.w)%t.w,ty=(int)((v-Math.Floor(v))*t.h)%t.h; int to=(ty*t.w+tx)*4;
          if(P.mode=="MASK"&&t.d[to+3]<128) continue; double nx=b0*P.n[3*a]+b1*P.n[3*b]+b2*P.n[3*e],ny=b0*P.n[3*a+1]+b1*P.n[3*b+1]+b2*P.n[3*e+1],nz=b0*P.n[3*a+2]+b1*P.n[3*b+2]+b2*P.n[3*e+2],nl=Math.Sqrt(nx*nx+ny*ny+nz*nz)+1e-9;
          double s=Lit(nx/nl,ny/nl,nz/nl); z[o]=d; col[3*o]=(float)(t.d[to]*s); col[3*o+1]=(float)(t.d[to+1]*s); col[3*o+2]=(float)(t.d[to+2]*s); } } }
    var C=new double[N*N*3]; var al=new double[N*N]; var known=new bool[N*N]; double sum=0; int cnt=0;
    for(int y=0;y<N;y++) for(int x=0;x<N;x++){ int o=y*N+x,n=0; for(int j=0;j<S;j++) for(int i=0;i<S;i++){ int q=(y*S+j)*R+x*S+i; if(z[q]<1e8){ n++; for(int m=0;m<3;m++) C[3*o+m]+=col[3*q+m]; } } if(n>0){ known[o]=true; for(int m=0;m<3;m++) C[3*o+m]/=n; } al[o]=n/(double)(S*S); if(al[o]>0.5){ sum+=C[3*o+1]; cnt++; } }
    for(int pass=0;pass<N;pass++){ var nk=(bool[])known.Clone(); bool any=false; for(int y=0;y<N;y++) for(int x=0;x<N;x++){ int o=y*N+x; if(known[o]) continue; int n=0; double r=0,g=0,b=0; for(int j=-1;j<2;j++) for(int i=-1;i<2;i++){ int X=x+i,Y=y+j; if(X<0||Y<0||X>=N||Y>=N||!known[Y*N+X]) continue; int q=3*(Y*N+X); n++; r+=C[q];g+=C[q+1];b+=C[q+2]; } if(n>0){ C[3*o]=r/n;C[3*o+1]=g/n;C[3*o+2]=b/n; nk[o]=true; any=true; } } known=nk; if(!any) break; }
    using(var bmp=new Bitmap(N,N,System.Drawing.Imaging.PixelFormat.Format32bppArgb)){ for(int y=0;y<N;y++) for(int x=0;x<N;x++){ int o=y*N+x; int a=y==0||x==0||x==N-1?0:(int)(al[o]*255); bmp.SetPixel(x,y,Color.FromArgb(a,(int)Math.Min(255,C[3*o+2]),(int)Math.Min(255,C[3*o+1]),(int)Math.Min(255,C[3*o]))); } bmp.Save(outPng,System.Drawing.Imaging.ImageFormat.Png); }
    return outPng+" solid px "+cnt+" mean green "+(sum/cnt).ToString("0"); }
}
'@
foreach ($job in @(@('i98oak', 'spz98_oakimp_256.png'), @('i98gtree', 'spz98_gtreeimp_256.png'))) {
    # reference = the tree with the fewest vertices inside its card radius, i.e. no neighbour in the picture
    $best = $null
    foreach ($f in Get-ChildItem "$world\Models\spz_b_gtree_*_lod.glb") {
        foreach ($c in [Glb]::Cards($f.FullName)) {
            if ($c.mat -ne $job[0]) { continue }
            $n = [Glb]::Near($c)
            if ($n -gt 0 -and ($null -eq $best -or $n -lt $best.n)) { $best = @{ n = $n; card = $c } }
        }
    }
    if ($null -eq $best) { throw "no $($job[0]) card found" }
    [Bake]::Run($best.card, $best.card.w, $best.card.h, $world, "$world\oztex\$($job[1])")
}