"""The networks besides Demucs that separate.py can run: BS-RoFormer, Mel-Band RoFormer and SCNet.

Written for Yosegi after the papers and the published code, only for using a model and not for training one, and with nothing
but PyTorch. The names of the parts are those of the published code, because the weights are stored under them:

BS-RoFormer (arXiv 2309.02612) and Mel-Band RoFormer (arXiv 2310.01809)
    github.com/lucidrains/BS-RoFormer, MIT, Copyright (c) 2023 Phil Wang
SCNet (arXiv 2401.13276)
    github.com/starrytong/SCNet, MIT, Copyright (c) 2024 starrytong
Both as they are used in github.com/ZFTurbo/Music-Source-Separation-Training, MIT, Copyright (c) 2024 Roman Solovyev (ZFTurbo)

    Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation
    files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy,
    modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the
    Software is furnished to do so, subject to the following conditions:

    The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
    Software.

    THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
    WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
    COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
    OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

All of them take (1, 2, samples) at 44.1 kHz and give (1, stems, 2, samples).
"""
import math

import torch
import torch.nn.functional as F
from torch import nn


# ---------- RoFormer ----------

class RMSNorm(nn.Module):
    def __init__(self, dim: int):
        super().__init__()
        self.scale = dim ** 0.5
        self.gamma = nn.Parameter(torch.ones(dim))

    def forward(self, x):
        return F.normalize(x, dim=-1) * self.scale * self.gamma


class Rotary(nn.Module):
    """Tells each place in a row by turning pairs of numbers, slowly for some pairs and quickly for others."""

    def __init__(self, dim: int):
        super().__init__()
        self.freqs = nn.Parameter(1 / 10000 ** (torch.arange(0, dim, 2).float() / dim), requires_grad=False)

    def forward(self, x):
        angle = torch.outer(torch.arange(x.shape[-2], device=x.device, dtype=self.freqs.dtype), self.freqs)
        cos, sin = angle.cos().to(x.dtype), angle.sin().to(x.dtype)
        a, b = x[..., 0::2], x[..., 1::2]
        return torch.stack((a * cos - b * sin, b * cos + a * sin), dim=-1).flatten(-2)


class Attention(nn.Module):
    def __init__(self, dim: int, heads: int, dim_head: int, rotary: Rotary):
        super().__init__()
        self.heads = heads
        self.rotary_embed = rotary
        self.norm = RMSNorm(dim)
        self.to_qkv = nn.Linear(dim, heads * dim_head * 3, bias=False)
        self.to_gates = nn.Linear(dim, heads)
        self.to_out = nn.Sequential(nn.Linear(heads * dim_head, dim, bias=False))

    def forward(self, x):
        x = self.norm(x)
        q, k, v = self.to_qkv(x).unflatten(-1, (3, self.heads, -1)).permute(2, 0, 3, 1, 4)
        out = F.scaled_dot_product_attention(self.rotary_embed(q), self.rotary_embed(k), v)
        out = out * self.to_gates(x).transpose(1, 2)[..., None].sigmoid()
        return self.to_out(out.transpose(1, 2).flatten(2))


class FeedForward(nn.Module):
    def __init__(self, dim: int):
        super().__init__()
        # The empty one is where the published code leaves out numbers while it learns. The names count on it.
        self.net = nn.Sequential(RMSNorm(dim), nn.Linear(dim, dim * 4), nn.GELU(), nn.Identity(), nn.Linear(dim * 4, dim))

    def forward(self, x):
        return self.net(x)


class Transformer(nn.Module):
    def __init__(self, dim: int, depth: int, heads: int, dim_head: int, rotary: Rotary, norm: bool):
        super().__init__()
        self.layers = nn.ModuleList(nn.ModuleList([Attention(dim, heads, dim_head, rotary), FeedForward(dim)]) for _ in range(depth))
        self.norm = RMSNorm(dim) if norm else nn.Identity()

    def forward(self, x):
        for attention, forward in self.layers:
            x = attention(x) + x
            x = forward(x) + x
        return self.norm(x)


class BandSplit(nn.Module):
    def __init__(self, dim: int, sizes: list):
        super().__init__()
        self.sizes = sizes
        self.to_features = nn.ModuleList(nn.Sequential(RMSNorm(n), nn.Linear(n, dim)) for n in sizes)

    def forward(self, x):
        return torch.stack([f(part) for f, part in zip(self.to_features, x.split(self.sizes, -1))], -2)


class MaskEstimator(nn.Module):
    def __init__(self, dim: int, sizes: list, depth: int, factor: int):
        super().__init__()

        def mlp(n: int):
            sizes_ = [dim] + [dim * factor] * (depth - 1) + [n * 2]
            net = []
            for a, b in zip(sizes_, sizes_[1:]):
                net += [nn.Linear(a, b), nn.Tanh()]
            return nn.Sequential(nn.Sequential(*net[:-1]), nn.GLU(-1))

        self.to_freqs = nn.ModuleList(mlp(n) for n in sizes)

    def forward(self, x):
        return torch.cat([f(band) for f, band in zip(self.to_freqs, x.unbind(-2))], -1)


def mel_bands(bands: int, rate: int, n_fft: int):
    """Which frequencies belong to which band: a table of yes and no, one row for each band.

    The bands are triangles on the scale of Slaney's Auditory Toolbox, straight up to 1000 Hz and logarithmic above, as librosa
    makes them. Neighbours overlap, and the first and the last frequency are taken in although their triangles are empty there.
    """
    step, knee = 200 / 3, 1000.0
    slope = math.log(6.4) / 27

    def to_mel(f: float) -> float:
        return f / step if f < knee else knee / step + math.log(f / knee) / slope

    def to_hz(m: float) -> float:
        return m * step if m < knee / step else knee * math.exp(slope * (m - knee / step))

    top = to_mel(rate / 2)
    edges = [to_hz(top * i / (bands + 1)) for i in range(bands + 2)]
    freqs = [rate * i / n_fft for i in range(n_fft // 2 + 1)]
    inside = torch.tensor([[edges[b] < f < edges[b + 2] for f in freqs] for b in range(bands)])
    inside[0, 0] = inside[-1, -1] = True
    if not bool(inside.any(0).all()):
        raise ValueError("some frequencies belong to no band")
    return inside


class RoFormer(nn.Module):
    """BS-RoFormer with bands side by side, or Mel-Band RoFormer with bands that overlap, when `bands` is a number."""

    def __init__(self, dim: int, depth: int, bands, stems: int, factor: int = 4, heads: int = 8, dim_head: int = 64, n_fft: int = 2048, hop: int = 441, mask_depth: int = 2):
        super().__init__()
        mel = isinstance(bands, int)
        self.n_fft, self.hop, self.stems = n_fft, hop, stems
        time, freq = Rotary(dim_head), Rotary(dim_head)
        self.layers = nn.ModuleList(nn.ModuleList(Transformer(dim, 1, heads, dim_head, r, mel) for r in (time, freq)) for _ in range(depth))
        if mel:
            inside = mel_bands(bands, 44100, n_fft)
            counts = inside.sum(1).tolist()
            index = torch.arange(n_fft // 2 + 1).expand(bands, -1)[inside]
            # Left and right lie next to each other for each frequency.
            self.register_buffer("index", (index[:, None] * 2 + torch.arange(2)).flatten(), persistent=False)
            self.register_buffer("shared", inside.sum(0).repeat_interleave(2)[:, None].float(), persistent=False)
        else:
            counts = list(bands)
            if sum(counts) != n_fft // 2 + 1:
                raise ValueError("the bands do not fit the frequencies")
            self.index = None
            self.final_norm = RMSNorm(dim)
        sizes = [4 * n for n in counts]  # two channels with two numbers each
        self.band_split = BandSplit(dim, sizes)
        self.mask_estimators = nn.ModuleList(MaskEstimator(dim, sizes, mask_depth, factor) for _ in range(stems))

    def forward(self, audio):
        n = audio.shape[-1]
        win = torch.hann_window(self.n_fft, device=audio.device)
        spec = torch.stft(audio[0], self.n_fft, self.hop, window=win, return_complex=True)  # channel, frequency, time
        spec = spec.transpose(0, 1).flatten(0, 1)  # frequency and channel, time
        x = spec if self.index is None else spec[self.index]
        x = self.band_split(torch.view_as_real(x).transpose(0, 1).flatten(1))  # time, band, feature
        for time, freq in self.layers:
            x = time(x.transpose(0, 1)).transpose(0, 1)
            x = freq(x)
        if self.index is None:
            x = self.final_norm(x)
        out = []
        for estimate in self.mask_estimators:  # one after the other, so that all of them take the memory of one
            mask = torch.view_as_complex(estimate(x).unflatten(-1, (-1, 2)).contiguous()).transpose(0, 1)
            if self.index is not None:
                mask = torch.zeros_like(spec).index_add_(0, self.index, mask.to(spec.dtype)) / self.shared
            y = (spec * mask).unflatten(0, (-1, 2)).transpose(0, 1).clone()
            y[:, 0] = 0
            out.append(torch.istft(y, self.n_fft, self.hop, window=win, length=n))
        return torch.stack(out)[None]


# ---------- SCNet ----------

class Swish(nn.Module):
    def forward(self, x):
        return x * x.sigmoid()


class ConvolutionModule(nn.Module):
    def __init__(self, channels: int, depth: int, compress: int = 4, kernel: int = 3):
        super().__init__()
        inner = channels // compress
        self.layers = nn.ModuleList(nn.Sequential(
            nn.GroupNorm(1, channels), nn.Conv1d(channels, inner * 2, kernel, padding=kernel // 2), nn.GLU(1),
            nn.Conv1d(inner, inner, kernel, padding=kernel // 2, groups=inner), nn.GroupNorm(1, inner), Swish(),
            nn.Conv1d(inner, channels, 1)) for _ in range(depth))

    def forward(self, x):
        for layer in self.layers:
            x = x + layer(x)
        return x


class FusionLayer(nn.Module):
    def __init__(self, channels: int):
        super().__init__()
        self.conv = nn.Conv2d(channels * 2, channels * 2, 3, padding=1)

    def forward(self, x, skip):
        return F.glu(self.conv((x + skip).repeat(1, 2, 1, 1)), 1)


class SDlayer(nn.Module):
    """Makes three bands shorter, the high ones more than the low ones."""

    def __init__(self, a: int, b: int, bands: list):
        super().__init__()
        self.bands = bands
        self.convs = nn.ModuleList(nn.Conv2d(a, b, (kernel, 1), (stride, 1)) for _, stride, kernel in bands)

    def forward(self, x):
        n = x.shape[2]
        low, mid = self.bands[0][0], self.bands[1][0]
        cuts = [0, math.ceil(n * low), math.ceil(n * (low + mid)), n]
        out, sizes = [], []
        for conv, (_, stride, kernel), a, b in zip(self.convs, self.bands, cuts, cuts[1:]):
            pad = kernel - stride if stride == 1 else (stride - (b - a) % stride) % stride
            out.append(conv(F.pad(x[:, :, a:b], (0, 0, pad // 2, pad - pad // 2))))
            sizes.append(b - a)
        return out, sizes


class SUlayer(nn.Module):
    """Makes them as long again as they were."""

    def __init__(self, a: int, b: int, bands: list):
        super().__init__()
        self.convtrs = nn.ModuleList(nn.ConvTranspose2d(a, b, (kernel, 1), (stride, 1)) for _, stride, kernel in bands)

    def forward(self, x, lengths, sizes):
        out = []
        for conv, part, size in zip(self.convtrs, x.split(lengths, 2), sizes):
            y = conv(part)
            cut = abs(size - y.shape[2]) // 2
            out.append(y[:, :, cut:cut + size])
        return torch.cat(out, 2)


class SDblock(nn.Module):
    def __init__(self, a: int, b: int, bands: list, depths: list):
        super().__init__()
        self.SDlayer = SDlayer(a, b, bands)
        self.conv_modules = nn.ModuleList(ConvolutionModule(b, d) for d in depths)
        self.globalconv = nn.Conv2d(b, b, 3, 1, 1)

    def forward(self, x):
        parts, sizes = self.SDlayer(x)
        done = []
        for conv, p in zip(self.conv_modules, parts):
            b, c, f, t = p.shape
            done.append(F.gelu(conv(p.transpose(1, 2).reshape(b * f, c, t)).view(b, f, c, t).transpose(1, 2)))
        whole = torch.cat(done, 2)
        return self.globalconv(whole), whole, [p.shape[2] for p in done], sizes


class DualPathRNN(nn.Module):
    def __init__(self, dim: int):
        super().__init__()
        self.lstm_layers = nn.ModuleList(nn.LSTM(dim, dim, bidirectional=True, batch_first=True) for _ in range(2))
        self.linear_layers = nn.ModuleList(nn.Linear(dim * 2, dim) for _ in range(2))
        self.norm_layers = nn.ModuleList(nn.GroupNorm(1, dim) for _ in range(2))

    def forward(self, x):
        b, c, f, t = x.shape
        y = self.norm_layers[0](x).permute(0, 3, 2, 1).reshape(b * t, f, c)
        x = x + self.linear_layers[0](self.lstm_layers[0](y)[0]).view(b, t, f, c).permute(0, 3, 2, 1)
        y = self.norm_layers[1](x).permute(0, 2, 3, 1).reshape(b * f, t, c)
        return x + self.linear_layers[1](self.lstm_layers[1](y)[0]).view(b, f, t, c).permute(0, 3, 1, 2)


class SeparationNet(nn.Module):
    """Looks at the frequencies and at the times in turn, and every other time at how they change over time."""

    def __init__(self, dim: int, depth: int):
        super().__init__()
        self.dp_modules = nn.ModuleList(DualPathRNN(dim * (1 + i % 2)) for i in range(depth))

    def forward(self, x):
        for i, m in enumerate(self.dp_modules):
            x = m(x).float()
            if i % 2 == 0:
                y = torch.fft.rfft(x, dim=3, norm="ortho")
                x = torch.cat([y.real, y.imag], 1)
            else:
                x = torch.fft.irfft(torch.complex(*x.contiguous().chunk(2, 1)), dim=3, norm="ortho")
        return x


class SCNet(nn.Module):
    def __init__(self, dims: list, bands: list, depths: list, stems: int, layers: int, n_fft: int = 4096, hop: int = 1024):
        super().__init__()
        self.stems, self.n_fft, self.hop = stems, n_fft, hop
        bands = [tuple(b) for b in bands]  # share of the frequencies, stride, kernel
        self.encoder = nn.ModuleList(SDblock(a, b, bands, depths) for a, b in zip(dims, dims[1:]))
        self.decoder = nn.ModuleList(nn.Sequential(FusionLayer(b), SUlayer(b, a if i else a * stems, bands)) for i, (a, b) in reversed(list(enumerate(zip(dims, dims[1:])))))
        self.separation_net = SeparationNet(dims[-1], layers)

    def forward(self, audio):
        n = audio.shape[-1]
        pad = self.hop - n % self.hop
        if (n + pad) // self.hop % 2 == 0:  # an odd number of moments, so that going there and back ends where it began
            pad += self.hop
        # The published code has no window here, so the weights were made without one.
        spec = torch.stft(F.pad(audio[0], (0, pad)), self.n_fft, self.hop, window=torch.ones(self.n_fft, device=audio.device), normalized=True, return_complex=True)
        x = torch.view_as_real(spec).permute(0, 3, 1, 2).flatten(0, 1)[None]
        f, t = x.shape[2:]
        kept = []
        for e in self.encoder:
            x, *rest = e(x)
            kept.append(rest)
        x = self.separation_net(x)
        for fusion, up in self.decoder:
            skip, lengths, sizes = kept.pop()
            x = up(fusion(x, skip), lengths, sizes)
        x = torch.view_as_complex(x.reshape(self.stems * 2, 2, f, t).permute(0, 2, 3, 1).contiguous())
        y = torch.istft(x, self.n_fft, self.hop, window=torch.ones(self.n_fft, device=audio.device), normalized=True)
        return y.view(1, self.stems, 2, -1)[..., :n]


NETWORKS = {"roformer": RoFormer, "scnet": SCNet}
