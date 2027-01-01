#!/usr/bin/env python3
"""Local Real-ESRGAN texture upscaling helpers."""

from __future__ import annotations

import argparse
import os
import queue
import subprocess
import sys
import threading
import time
import urllib.request
from pathlib import Path


import numpy as np
import torch
import torch.nn as nn
import torch.nn.functional as F


# ---------------------------------------------------------------------------
# Paths / defaults
# ---------------------------------------------------------------------------
ROOT = Path(__file__).resolve().parents[1]
MODELS_DIR = ROOT / "models"
# Real-ESRGAN RRDBNet (minimal, no basicsr dependency)
# ---------------------------------------------------------------------------


def _make_layer(block, n_layers, **kw):
    return nn.Sequential(*[block(**kw) for _ in range(n_layers)])


class ResidualDenseBlock(nn.Module):
    def __init__(self, num_feat=64, num_grow_ch=32):
        super().__init__()
        self.conv1 = nn.Conv2d(num_feat, num_grow_ch, 3, 1, 1)
        self.conv2 = nn.Conv2d(num_feat + num_grow_ch, num_grow_ch, 3, 1, 1)
        self.conv3 = nn.Conv2d(num_feat + 2 * num_grow_ch, num_grow_ch, 3, 1, 1)
        self.conv4 = nn.Conv2d(num_feat + 3 * num_grow_ch, num_grow_ch, 3, 1, 1)
        self.conv5 = nn.Conv2d(num_feat + 4 * num_grow_ch, num_feat, 3, 1, 1)
        self.lrelu = nn.LeakyReLU(negative_slope=0.2, inplace=True)

    def forward(self, x):
        x1 = self.lrelu(self.conv1(x))
        x2 = self.lrelu(self.conv2(torch.cat((x, x1), 1)))
        x3 = self.lrelu(self.conv3(torch.cat((x, x1, x2), 1)))
        x4 = self.lrelu(self.conv4(torch.cat((x, x1, x2, x3), 1)))
        x5 = self.conv5(torch.cat((x, x1, x2, x3, x4), 1))
        return x5 * 0.2 + x


class RRDB(nn.Module):
    def __init__(self, num_feat, num_grow_ch=32):
        super().__init__()
        self.rdb1 = ResidualDenseBlock(num_feat, num_grow_ch)
        self.rdb2 = ResidualDenseBlock(num_feat, num_grow_ch)
        self.rdb3 = ResidualDenseBlock(num_feat, num_grow_ch)

    def forward(self, x):
        out = self.rdb1(x)
        out = self.rdb2(out)
        out = self.rdb3(out)
        return out * 0.2 + x


class RRDBNet(nn.Module):
    def __init__(
        self,
        num_in_ch=3,
        num_out_ch=3,
        scale=4,
        num_feat=64,
        num_block=23,
        num_grow_ch=32,
    ):
        super().__init__()
        self.scale = scale
        if scale == 2:
            num_in_ch = num_in_ch * 4
        elif scale == 1:
            num_in_ch = num_in_ch * 16
        self.conv_first = nn.Conv2d(num_in_ch, num_feat, 3, 1, 1)
        self.body = _make_layer(RRDB, num_block, num_feat=num_feat, num_grow_ch=num_grow_ch)
        self.conv_body = nn.Conv2d(num_feat, num_feat, 3, 1, 1)
        self.conv_up1 = nn.Conv2d(num_feat, num_feat, 3, 1, 1)
        self.conv_up2 = nn.Conv2d(num_feat, num_feat, 3, 1, 1)
        self.conv_hr = nn.Conv2d(num_feat, num_feat, 3, 1, 1)
        self.conv_last = nn.Conv2d(num_feat, num_out_ch, 3, 1, 1)
        self.lrelu = nn.LeakyReLU(negative_slope=0.2, inplace=True)

    def forward(self, x):
        if self.scale == 2:
            feat = F.pixel_unshuffle(x, 2)
        elif self.scale == 1:
            feat = F.pixel_unshuffle(x, 4)
        else:
            feat = x
        feat = self.conv_first(feat)
        body_feat = self.conv_body(self.body(feat))
        feat = feat + body_feat
        feat = self.lrelu(self.conv_up1(F.interpolate(feat, scale_factor=2, mode="nearest")))
        feat = self.lrelu(self.conv_up2(F.interpolate(feat, scale_factor=2, mode="nearest")))
        out = self.conv_last(self.lrelu(self.conv_hr(feat)))
        return out


class SRVGGNetCompact(nn.Module):
    """realesr-general-x4v3 — much faster than RRDB, still strong quality."""

    def __init__(self, num_in_ch=3, num_out_ch=3, num_feat=64, num_conv=32, upscale=4, act_type="prelu"):
        super().__init__()
        self.num_in_ch = num_in_ch
        self.num_out_ch = num_out_ch
        self.num_feat = num_feat
        self.num_conv = num_conv
        self.upscale = upscale
        self.scale = upscale

        self.body = nn.ModuleList()
        self.body.append(nn.Conv2d(num_in_ch, num_feat, 3, 1, 1))
        if act_type == "prelu":
            self.body.append(nn.PReLU(num_parameters=num_feat))
        for _ in range(num_conv):
            self.body.append(nn.Conv2d(num_feat, num_feat, 3, 1, 1))
            if act_type == "prelu":
                self.body.append(nn.PReLU(num_parameters=num_feat))
        self.body.append(nn.Conv2d(num_feat, num_out_ch * upscale * upscale, 3, 1, 1))
        self.upsampler = nn.PixelShuffle(upscale)

    def forward(self, x):
        out = x
        for i in range(0, len(self.body)):
            out = self.body[i](out)
        out = self.upsampler(out)
        base = F.interpolate(x, scale_factor=self.upscale, mode="nearest")
        return out + base


# ---------------------------------------------------------------------------
# Model load / download
# ---------------------------------------------------------------------------


def download_model(name): return MODELS_DIR / (name + '.pth')

def load_model(
    scale: int,
    device: torch.device,
    fp16: bool,
    compile_model: bool = False,
    model_name: str = "quality",
) -> nn.Module:
    """model_name: quality=RealESRGAN RRDB | fast=realesr-general-x4v3 compact"""
    if scale not in (2, 4):
        raise ValueError("scale must be 2 or 4")

    if model_name == "fast":
        # native 4x network; for 2x we run 4x then area-downsample (still >> RRDB speed)
        weights = download_model("realesr-general-x4v3")
        net = SRVGGNetCompact(num_in_ch=3, num_out_ch=3, num_feat=64, num_conv=32, upscale=4, act_type="prelu")
        ckpt = torch.load(weights, map_location="cpu", weights_only=True)
        state = ckpt["params"] if "params" in ckpt else ckpt
        net.load_state_dict(state, strict=True)
        net.out_scale = scale
        net.native_scale = 4
    else:
        name = "RealESRGAN_x2plus" if scale == 2 else "RealESRGAN_x4plus"
        weights = download_model(name)
        net = RRDBNet(num_in_ch=3, num_out_ch=3, scale=scale, num_feat=64, num_block=23, num_grow_ch=32)
        ckpt = torch.load(weights, map_location="cpu", weights_only=True)
        key = "params_ema" if "params_ema" in ckpt else "params" if "params" in ckpt else None
        state = ckpt[key] if key else ckpt
        net.load_state_dict(state, strict=True)
        net.out_scale = scale
        net.native_scale = scale

    net = net.to(device=device, memory_format=torch.channels_last).eval()
    if fp16:
        net = net.half()
    if compile_model:
        print("Compiling model (first batch slower)...")
        net = torch.compile(net, mode="reduce-overhead")
    print(f"Model : {model_name} (native {getattr(net, 'native_scale', scale)}x -> out {scale}x)")
    return net


# ---------------------------------------------------------------------------
# Inference helpers
# ---------------------------------------------------------------------------


@torch.inference_mode()
def upscale_batch(
    model: nn.Module,
    frames_bgr: np.ndarray,
    device: torch.device,
    fp16: bool,
    scale: int,
) -> np.ndarray:
    """frames_bgr: (N,H,W,3) uint8 BGR -> (N,H*s,W*s,3) uint8 BGR contiguous"""
    n, h, w, _ = frames_bgr.shape
    native = int(getattr(model, "native_scale", scale))
    # pad for pixel_unshuffle (quality/x2) and general alignment
    align = 2 if native == 2 else 1
    pad_h = (align - h % align) % align if align > 1 else 0
    pad_w = (align - w % align) % align if align > 1 else 0

    t = torch.from_numpy(frames_bgr).to(device, non_blocking=True)
    t = t.permute(0, 3, 1, 2).flip(1).contiguous(memory_format=torch.channels_last)
    t = t.half() if fp16 else t.float()
    t = t.div_(255.0)
    if pad_h or pad_w:
        t = F.pad(t, (0, pad_w, 0, pad_h), mode="reflect")

    out = model(t)
    # compact model is native 4x; downscale to requested out scale if needed
    if native != scale:
        out = F.interpolate(out, size=(h * scale, w * scale), mode="area")
    else:
        out = out[:, :, : h * scale, : w * scale]
    out = out.float().mul_(255.0).clamp_(0, 255).byte()
    out = out.flip(1).permute(0, 2, 3, 1).contiguous()
    return out.cpu().numpy()
