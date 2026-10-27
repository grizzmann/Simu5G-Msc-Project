#!/usr/bin/env python3
#
#                  Simu5G
#
# Copyright (C) 2012-2021 Giovanni Nardini, Giovanni Stea, Antonio Virdis et al. (University of Pisa)
# Copyright (C) 2022-2026 Giovanni Nardini, Giovanni Stea et al. (University of Pisa)
#
# This file is part of a software released under the license included in file
# "license.pdf". Please read LICENSE and README files before using it.
# The above files and the present reference are part of the software itself,
# and cannot be removed from it.
#
"""
Grades the path-loss *.test files in this directory against the specification.

The formulas below are transcribed from the specification tables, not from the
model code, so that the tests compare the model against the specification
rather than against itself:

    3GPP TR 36.814 v9.2.0,  Table A.2.1.1-2, Table B.1.2.1-1 and Table B.1.2.1-2
    3GPP TR 36.873 v12.7.0, Table 7.1-1, Table 7.2-1, Table 7.2-2 and Table 7.3-6
    3GPP TR 38.901 v16.1.0, Table 7.4.1-1, Table 7.4.2-1 and section 7.4.3
    3GPP TR 38.811 v15.4.0, Table 6.6.1-1, Tables 6.6.2-1 to 6.6.2-3,
                            Table 6.6.6.2.1-1, eq. 6.6-2, 6.6-3, 6.6-8, 6.6-13
    Pradhan and Dawadi, Discover Networks 2:24 (2026), eq. 13 (the Doppler
                            speed of the NTN links)

The Doppler speed the channel model uses depends on its geometry option:
eq. 13 on the playground vectors for the flat geometries (as Simu5G 1.3.0
computed it), eq. 13 on the points mapped onto the sphere for the spherical
one -- which this script obtains as the numerical time derivative of its own
spherical slant range, sharing no formula with the model.

Nothing here is adjusted to match the model: where a formula and the model
disagreed, the formula won and the model was corrected.

Each test reports every data point it checks as a record on its standard
output, naming the formula below that says what the model ought to have
returned:

    #CASE ref=t901_umi_los scenario=URBAN_MICROCELL hBS=10 hUT=1.5 h=20 W=20
          fc=3.5 d3D=21.5 d2D=20 los=1 actual=71.26256854533 tol=1e-06

    ./pathloss_reference.py --grade work/Tr38901PathLoss/test.out

evaluates the named formula at those of the reported parameters it declares,
compares, and prints a line per case plus a "graded=N failures=M" summary. Each
test file runs this on its own output as a %postrun-command and matches that
summary, so no expected value is ever written down: a data point is defined
once, by the call in the .test file that produces it.

A parameter a report fixes rather than reads is therefore not a parameter of
the transcribed formula -- the average building height of the TR 38.901 rural
scenario is a local constant, and what a test sets hBuilding to is ignored for
those cases. Renaming a formula parameter changes what the record must supply,
so the two sides cannot drift apart silently: a missing parameter is a graded
failure, not a wrong number.

To work out the value of a new case, write the case and run the test. The
failure line prints what the specification says it should have been.

When the model and this script disagree, the script is right until the
specification says otherwise. Do not adjust it to make a test pass.
"""
import inspect
import math
import re
import sys

C = 3.0e8
log10 = math.log10
pi = math.pi


# ============================================================== TR 36.814
# The TR 36.814 formulas are functions of a single distance, which the records
# report as d, and of the actual building height and street width.
def t814_inh(d, fc, los):
    # LOS:  PL = 16.9 log10(d) + 32.8 + 20 log10(fc)
    # NLOS: PL = 43.3 log10(d) + 11.5 + 20 log10(fc)
    return (16.9 * log10(d) + 32.8 if los else 43.3 * log10(d) + 11.5) + 20 * log10(fc)


def _dbp_effective(fc, hBS, hUT):
    # UMi/UMa breakpoint: d'BP = 4 h'BS h'UT fc/c, with h'= h - 1.0 m
    return 4 * (hBS - 1) * (hUT - 1) * (fc * 1e9) / C


def _dbp_actual(fc, hBS, hUT):
    # RMa/SMa breakpoint: dBP = 2 pi hBS hUT fc/c, with the actual heights
    return 2 * pi * hBS * hUT * (fc * 1e9) / C


def _t814_umi_uma_los(d, fc, hBS, hUT):
    # PL = 22 log10(d) + 28 + 20 log10(fc)                          d < d'BP
    # PL = 40 log10(d) + 7.8 - 18 log10(h'BS) - 18 log10(h'UT)
    #      + 2 log10(fc)                                            d > d'BP
    if d < _dbp_effective(fc, hBS, hUT):
        return 22 * log10(d) + 28 + 20 * log10(fc)
    return 40 * log10(d) + 7.8 - 18 * log10(hBS - 1) - 18 * log10(hUT - 1) + 2 * log10(fc)


def t814_umi_los(d, fc, hBS, hUT):
    return _t814_umi_uma_los(d, fc, hBS, hUT)


def t814_uma_los(d, fc, hBS, hUT):
    # UMa LOS is the UMi LOS formula, at the UMa antenna height.
    return _t814_umi_uma_los(d, fc, hBS, hUT)


def t814_umi_nlos(d, fc):
    # PL = 36.7 log10(d) + 22.7 + 26 log10(fc)
    return 36.7 * log10(d) + 22.7 + 26 * log10(fc)


def _macro_nlos(d, fc, hBS, hUT, W, h):
    # Shared by the UMa, SMa and RMa NLOS branches, and reached from the later
    # reports as well.
    # PL = 161.04 - 7.1 log10(W) + 7.5 log10(h)
    #      - (24.37 - 3.7 (h/hBS)^2) log10(hBS)
    #      + (43.42 - 3.1 log10(hBS)) (log10(d) - 3)
    #      + 20 log10(fc) - (3.2 (log10(11.75 hUT))^2 - 4.97)
    return (161.04 - 7.1 * log10(W) + 7.5 * log10(h)
            - (24.37 - 3.7 * (h / hBS) ** 2) * log10(hBS)
            + (43.42 - 3.1 * log10(hBS)) * (log10(d) - 3)
            + 20 * log10(fc)
            - (3.2 * log10(11.75 * hUT) ** 2 - 4.97))


def t814_macro_nlos(d, fc, hBS, hUT, W, h):
    return _macro_nlos(d, fc, hBS, hUT, W, h)


def t814_rma_sma_los(d, fc, hBS, hUT, h):
    # PL1 = 20 log10(40 pi d fc / 3) + min(0.03 h^1.72, 10) log10(d)
    #       - min(0.044 h^1.72, 14.77) + 0.002 log10(h) d           d < dBP
    # PL2 = PL1(dBP) + 40 log10(d / dBP)                            d > dBP
    a = min(0.03 * h ** 1.72, 10)
    b = min(0.044 * h ** 1.72, 14.77)
    dbp = _dbp_actual(fc, hBS, hUT)
    pl1 = lambda x: 20 * log10(40 * pi * x * fc / 3) + a * log10(x) - b + 0.002 * log10(h) * x
    return pl1(d) if d < dbp else pl1(dbp) + 40 * log10(d / dbp)


# Table B.1.2.1-2. Note: the table is an embedded image in the 3GPP source
# document. Its entries were read from Table A1-3 of Report ITU-R M.2135, the
# reference the TR 36.814 primary module is taken from, which carries the same
# table.
def t814_p_los_inh(d):
    # 1 for d <= 18; exp(-(d-18)/27) for 18 < d < 37; 0.5 for d >= 37
    return 1.0 if d <= 18 else (0.5 if d >= 37 else math.exp(-(d - 18) / 27))


def t814_p_los_umi(d):
    # min(18/d, 1) (1 - exp(-d/36)) + exp(-d/36)
    return min(18 / d, 1) * (1 - math.exp(-d / 36)) + math.exp(-d / 36)


def t814_p_los_uma(d):
    # min(18/d, 1) (1 - exp(-d/63)) + exp(-d/63)
    return min(18 / d, 1) * (1 - math.exp(-d / 63)) + math.exp(-d / 63)


def t814_p_los_rma(d):
    # 1 for d <= 10; exp(-(d-10)/1000) otherwise
    return 1.0 if d <= 10 else math.exp(-(d - 10) / 1000)


def t814_p_los_sma(d):
    # 1 for d <= 10; exp(-(d-10)/200) otherwise
    return 1.0 if d <= 10 else math.exp(-(d - 10) / 200)


# Shadowing standard deviation, sigma_SF column of Table B.1.2.1-1.
def t814_sigma_inh(los):
    return 3.0 if los else 4.0


def t814_sigma_umi(los):
    return 3.0 if los else 4.0


def t814_sigma_uma(los):
    return 4.0 if los else 6.0


def _rural_sigma(d, dbp, los):
    # LOS: 4 dB up to the breakpoint distance of the path-loss formula, 6 dB
    # beyond it. NLOS: 8 dB at any distance.
    if not los:
        return 8.0
    return 4.0 if d < dbp else 6.0


def t814_sigma_sma(d, fc, hBS, hUT, los):
    return _rural_sigma(d, _dbp_actual(fc, hBS, hUT), los)


def t814_sigma_rma(d, fc, hBS, hUT, los):
    return _rural_sigma(d, _dbp_actual(fc, hBS, hUT), los)


# Antenna radiation pattern, Table A.2.1.1-2: horizontal only, 70 degree
# half-power beamwidth, 25 dB front-to-back ratio. Returned as the positive
# number of dB to subtract.
def t814_antenna(phi):
    # A = min(12 (phi / 70)^2, 25)
    return min(12 * (phi / 70.0) ** 2, 25)


# ============================================================== TR 36.873
def t873_umi_los(d3D, d2D, fc, hBS, hUT):
    # PL = 22 log10(d3D) + 28 + 20 log10(fc)                        d2D < d'BP
    # PL = 40 log10(d3D) + 28 + 20 log10(fc)
    #      - 9 log10(d'BP^2 + (hBS - hUT)^2)                         d2D > d'BP
    dbp = _dbp_effective(fc, hBS, hUT)
    if d2D < dbp:
        return 22 * log10(d3D) + 28 + 20 * log10(fc)
    return 40 * log10(d3D) + 28 + 20 * log10(fc) - 9 * log10(dbp ** 2 + (hBS - hUT) ** 2)


def t873_umi_nlos(d3D, d2D, fc, hBS, hUT):
    # PL = max(PL_LOS, 36.7 log10(d3D) + 22.7 + 26 log10(fc) - 0.3 (hUT - 1.5))
    return max(t873_umi_los(d3D, d2D, fc, hBS, hUT),
               36.7 * log10(d3D) + 22.7 + 26 * log10(fc) - 0.3 * (hUT - 1.5))


def t873_uma_los(d3D, d2D, fc, hBS, hUT):
    # Same functional form as 3D-UMi LOS. The effective environment height is
    # hE = 1 m with probability 1/(1 + C(d2D, hUT)), and C = 0 for hUT < 13 m,
    # so hE = 1 m deterministically at the UE heights used by the tests.
    return t873_umi_los(d3D, d2D, fc, hBS, hUT)


def t873_uma_nlos(d3D, d2D, fc, hBS, hUT, W, h):
    # PL = max(PL_LOS,
    #          161.04 - 7.1 log10(W) + 7.5 log10(h)
    #          - (24.37 - 3.7 (h/hBS)^2) log10(hBS)
    #          + (43.42 - 3.1 log10(hBS)) (log10(d3D) - 3) + 20 log10(fc)
    #          - (3.2 (log10(17.625))^2 - 4.97) - 0.6 (hUT - 1.5))
    nlos = (161.04 - 7.1 * log10(W) + 7.5 * log10(h)
            - (24.37 - 3.7 * (h / hBS) ** 2) * log10(hBS)
            + (43.42 - 3.1 * log10(hBS)) * (log10(d3D) - 3) + 20 * log10(fc)
            - (3.2 * log10(17.625) ** 2 - 4.97) - 0.6 * (hUT - 1.5))
    return max(t873_uma_los(d3D, d2D, fc, hBS, hUT), nlos)


def _rma_los(d3D, d2D, fc, hBS, hUT, h):
    # Shared by TR 36.873 and TR 38.901.
    # PL1 = 20 log10(40 pi d3D fc / 3) + min(0.03 h^1.72, 10) log10(d3D)
    #       - min(0.044 h^1.72, 14.77) + 0.002 log10(h) d3D         d2D < dBP
    # PL2 = PL1(dBP) + 40 log10(d3D / dBP)                          d2D > dBP
    a = min(0.03 * h ** 1.72, 10)
    b = min(0.044 * h ** 1.72, 14.77)
    dbp = _dbp_actual(fc, hBS, hUT)
    pl1 = lambda x: 20 * log10(40 * pi * x * fc / 3) + a * log10(x) - b + 0.002 * log10(h) * x
    return pl1(d3D) if d2D < dbp else pl1(dbp) + 40 * log10(d3D / dbp)


def t873_rma_los(d3D, d2D, fc, hBS, hUT, h):
    # TR 36.873 reads the configured average building height.
    return _rma_los(d3D, d2D, fc, hBS, hUT, h)


def t873_rma_nlos(d3D, fc, hBS, hUT, W, h):
    # The macrocell NLOS formula, evaluated at the 3D distance and not capped
    # from below by the LOS branch.
    return _macro_nlos(d3D, fc, hBS, hUT, W, h)


# Clause 7.2.3: the 3D-UMi and 3D-UMa O2I loss is PL_tw + 0.5 d_2D-in, with
# PL_tw a flat 20 dB at every carrier frequency and no random term.
def t873_o2i(dIn):
    return 20.0 + 0.5 * dIn


# LOS probability, Table 7.2-2.
def t873_p_los_umi(d2D):
    # 1 for d2D <= 18; 18/d2D + exp(-d2D/36) (1 - 18/d2D) otherwise
    return 1.0 if d2D <= 18 else 18 / d2D + math.exp(-d2D / 36) * (1 - 18 / d2D)


def t873_p_los_uma(d2D, hUT):
    # 1 for d2D <= 18; [18/d2D + exp(-d2D/63) (1 - 18/d2D)]
    #                  [1 + C'(hUT) (5/4) (d2D/100)^3 exp(-d2D/150)] otherwise
    # with C'(hUT) = 0 for hUT <= 13 m, ((hUT-13)/10)^1.5 for 13 < hUT <= 23
    if d2D <= 18:
        return 1.0
    cc = 0 if hUT <= 13 else ((hUT - 13) / 10) ** 1.5
    return (18 / d2D + math.exp(-d2D / 63) * (1 - 18 / d2D)) * \
           (1 + cc * 1.25 * (d2D / 100) ** 3 * math.exp(-d2D / 150))


def t873_p_los_rma(d2D):
    # 1 for d2D <= 10; exp(-(d2D-10)/1000) otherwise
    return 1.0 if d2D <= 10 else math.exp(-(d2D - 10) / 1000)


# Shadowing standard deviation, Table 7.3-6.
def t873_sigma_umi(los):
    return 3.0 if los else 4.0


def t873_sigma_uma(los):
    return 4.0 if los else 6.0


def t873_sigma_rma(d2D, fc, hBS, hUT, los):
    return _rural_sigma(d2D, _dbp_actual(fc, hBS, hUT), los)


# Antenna radiation pattern, Table 7.1-1: 65 degree half-power beamwidth in
# both planes, each term and their sum capped at 30 dB, electrical downtilt
# 90 degrees. Returned as the positive number of dB to subtract.
def t873_antenna(phi, theta):
    # A_H = min(12 (phi / 65)^2, 30)
    # A_V = min(12 ((theta - 90) / 65)^2, 30)
    # A   = min(A_H + A_V, 30)
    ah = min(12 * (phi / 65.0) ** 2, 30)
    av = min(12 * ((theta - 90) / 65.0) ** 2, 30)
    return min(ah + av, 30)


# ============================================================== TR 38.901
def t901_inh_los(d3D, fc):
    # PL = 32.4 + 17.3 log10(d3D) + 20 log10(fc)
    return 32.4 + 17.3 * log10(d3D) + 20 * log10(fc)


def t901_inh_nlos(d3D, fc):
    # PL = max(PL_LOS, 38.3 log10(d3D) + 17.30 + 24.9 log10(fc))
    return max(t901_inh_los(d3D, fc), 38.3 * log10(d3D) + 17.30 + 24.9 * log10(fc))


def t901_umi_los(d3D, d2D, fc, hBS, hUT):
    # PL = 32.4 + 21 log10(d3D) + 20 log10(fc)                      d2D < dBP
    # PL = 32.4 + 40 log10(d3D) + 20 log10(fc)
    #      - 9.5 log10(dBP^2 + (hBS - hUT)^2)                        d2D > dBP
    dbp = _dbp_effective(fc, hBS, hUT)
    if d2D < dbp:
        return 32.4 + 21 * log10(d3D) + 20 * log10(fc)
    return 32.4 + 40 * log10(d3D) + 20 * log10(fc) - 9.5 * log10(dbp ** 2 + (hBS - hUT) ** 2)


def t901_umi_nlos(d3D, d2D, fc, hBS, hUT):
    # PL = max(PL_LOS, 35.3 log10(d3D) + 22.4 + 21.3 log10(fc) - 0.3 (hUT - 1.5))
    return max(t901_umi_los(d3D, d2D, fc, hBS, hUT),
               35.3 * log10(d3D) + 22.4 + 21.3 * log10(fc) - 0.3 * (hUT - 1.5))


def t901_uma_los(d3D, d2D, fc, hBS, hUT):
    # PL = 28 + 22 log10(d3D) + 20 log10(fc)                        d2D < dBP
    # PL = 28 + 40 log10(d3D) + 20 log10(fc)
    #      - 9 log10(dBP^2 + (hBS - hUT)^2)                          d2D > dBP
    # hE = 1 m for hUT < 13 m, as in TR 36.873.
    dbp = _dbp_effective(fc, hBS, hUT)
    if d2D < dbp:
        return 28 + 22 * log10(d3D) + 20 * log10(fc)
    return 28 + 40 * log10(d3D) + 20 * log10(fc) - 9 * log10(dbp ** 2 + (hBS - hUT) ** 2)


def t901_uma_nlos(d3D, d2D, fc, hBS, hUT):
    # PL = max(PL_LOS, 13.54 + 39.08 log10(d3D) + 20 log10(fc) - 0.6 (hUT - 1.5))
    return max(t901_uma_los(d3D, d2D, fc, hBS, hUT),
               13.54 + 39.08 * log10(d3D) + 20 * log10(fc) - 0.6 * (hUT - 1.5))


# TR 38.901 fixes the average building height at h = 5 m and the average street
# width at W = 20 m for RMa, so neither is a parameter of these two.
T901_RMA_H = 5.0
T901_RMA_W = 20.0


def t901_rma_los(d3D, d2D, fc, hBS, hUT):
    return _rma_los(d3D, d2D, fc, hBS, hUT, T901_RMA_H)


def t901_rma_nlos(d3D, d2D, fc, hBS, hUT):
    # PL = max(PL_LOS, the shared macrocell NLOS formula)
    return max(_rma_los(d3D, d2D, fc, hBS, hUT, T901_RMA_H),
               _macro_nlos(d3D, fc, hBS, hUT, T901_RMA_W, T901_RMA_H))


# LOS probability, Table 7.4.2-1. UMi, UMa and RMa are unchanged from
# TR 36.873; the indoor scenario is new.
def t901_p_los_umi(d2D):
    return t873_p_los_umi(d2D)


def t901_p_los_uma(d2D, hUT):
    return t873_p_los_uma(d2D, hUT)


def t901_p_los_rma(d2D):
    return t873_p_los_rma(d2D)


def t901_p_los_inh(d2D):
    # Indoor - Open office:
    #   1                                  d2D <= 5
    #   exp(-(d2D - 5) / 70.8)             5 < d2D <= 49
    #   0.54 exp(-(d2D - 49) / 211.7)      d2D > 49
    if d2D <= 5:
        return 1.0
    if d2D <= 49:
        return math.exp(-(d2D - 5) / 70.8)
    return 0.54 * math.exp(-(d2D - 49) / 211.7)


# Shadowing standard deviation, sigma_SF column of Table 7.4.1-1.
def t901_sigma_inh(los):
    return 3.0 if los else 8.03


def t901_sigma_umi(los):
    return 4.0 if los else 7.82


def t901_sigma_uma(los):
    return 4.0 if los else 6.0


def t901_sigma_rma(d2D, fc, hBS, hUT, los):
    return _rural_sigma(d2D, _dbp_actual(fc, hBS, hUT), los)


# Section 7.4.3.1 models the O2I loss as PL_tw + PL_in + N(0, sigma_P^2), with
# PL_in = 0.5 d_2D-in. Which PL_tw applies is a function of the scenario, not of
# the frequency alone:
#
#   Table 7.4.3-2 gives the two material-based models below. Both are applicable
#   to UMa and UMi-Street Canyon, only the low-loss one to RMa, and only the
#   high-loss one to InF.
#
#   Table 7.4.3-3 replaces them for UMa and UMi *single-frequency* simulations
#   below 6 GHz, for backwards compatibility with TR 36.873. It is not offered
#   for any other scenario. PL_tw = 20 dB, and sigma_P = 0, so the term is
#   deterministic.
#
# The report defines no O2I building penetration loss for the indoor-office
# scenario, so there is no value to expect there.
#
# The two material-based models carry a zero-mean normal variate, so only the
# mean of the loss over many draws has a reference value.
def t901_o2i_sub6(dIn):
    return 20.0 + 0.5 * dIn


def t901_o2i_lowloss_mean(fc, dIn):
    # 5 - 10 log10(0.3 10^(-L_glass/10) + 0.7 10^(-L_concrete/10)), sigma_P = 4.4
    l_glass = 2 + 0.2 * fc
    l_concrete = 5 + 4 * fc
    return 5 - 10 * log10(0.3 * 10 ** (-l_glass / 10) + 0.7 * 10 ** (-l_concrete / 10)) + 0.5 * dIn


def t901_o2i_highloss_mean(fc, dIn):
    # 5 - 10 log10(0.7 10^(-L_IIRglass/10) + 0.3 10^(-L_concrete/10)), sigma_P = 6.5
    l_iirglass = 23 + 0.3 * fc
    l_concrete = 5 + 4 * fc
    return 5 - 10 * log10(0.7 * 10 ** (-l_iirglass / 10) + 0.3 * 10 ** (-l_concrete / 10)) + 0.5 * dIn


# ============================================================== TR 38.811
# 3GPP TR 38.811 v15.4.0, section 6.6 (large scale model of the link between
# a satellite or HAPS and a ground terminal). The tables below are text in the
# 3GPP source document; the equations are embedded objects, read from the
# metafile renderings stored with them.
#
# The NTN settings are reported as numbers:
#   ntn     0 dense urban, 1 urban, 2 suburban, 3 rural
#   band    0 S band, 1 Ka band (the columns of tables 6.6.2-1 to 6.6.2-3)
#   geo     how a flat-playground position maps onto the report's sphere:
#           0 spherical, 1 flat, 2 flat elevation with the eq. 6.6-3 range
#           (the mapping of Simu5G 1.3.0)
#   interp  0 nearest reference elevation angle (sections 6.6.1 and 6.6.2),
#           1 linear interpolation between them (Simu5G 1.3.0; not the report)
#   scint, eq  scintillation loss enabled, terminal within +-20 deg of the
#           magnetic equator
#   Az      zenith attenuation of the atmospheric gases [dB]
#   h0      height of the platform above the terminal [m]

# Section 6.3: "The Earth is approximated as a true sphere with radius of 6371 km"
T811_EARTH_RADIUS = 6371e3
T811_REF_ANGLES = (10, 20, 30, 40, 50, 60, 70, 80, 90)

# Table 6.6.1-1: LOS probability [%], per reference elevation angle
T811_LOS_PERCENT = {
    #                     10    20    30    40    50    60    70    80    90
    'dense urban':     (28.2, 33.1, 39.8, 46.8, 53.7, 61.2, 73.8, 82.0, 98.1),
    'urban':           (24.6, 38.6, 49.3, 61.3, 72.6, 80.5, 91.9, 96.8, 99.2),
    'suburban, rural': (78.2, 86.9, 91.9, 92.9, 93.5, 94.0, 94.9, 95.2, 99.8),
}

# Tables 6.6.2-1 (dense urban), 6.6.2-2 (urban), 6.6.2-3 (suburban and rural),
# row by row:   S band: sigma_SF LOS, sigma_SF NLOS, CL NLOS,
#              Ka band: sigma_SF LOS, sigma_SF NLOS, CL NLOS     [dB]
T811_SF_CL = {
    'dense urban': {
        10: (3.5, 15.5, 34.3, 2.9, 17.1, 44.3),
        20: (3.4, 13.9, 30.9, 2.4, 17.1, 39.9),
        30: (2.9, 12.4, 29.0, 2.7, 15.6, 37.5),
        40: (3.0, 11.7, 27.7, 2.4, 14.6, 35.8),
        50: (3.1, 10.6, 26.8, 2.4, 14.2, 34.6),
        60: (2.7, 10.5, 26.2, 2.7, 12.6, 33.8),
        70: (2.5, 10.1, 25.8, 2.6, 12.1, 33.3),
        80: (2.3, 9.2, 25.5, 2.8, 12.3, 33.0),
        90: (1.2, 9.2, 25.5, 0.6, 12.3, 32.9),
    },
    'urban': {
        10: (4, 6, 34.3, 4, 6, 44.3),
        20: (4, 6, 30.9, 4, 6, 39.9),
        30: (4, 6, 29.0, 4, 6, 37.5),
        40: (4, 6, 27.7, 4, 6, 35.8),
        50: (4, 6, 26.8, 4, 6, 34.6),
        60: (4, 6, 26.2, 4, 6, 33.8),
        70: (4, 6, 25.8, 4, 6, 33.3),
        80: (4, 6, 25.5, 4, 6, 33.0),
        90: (4, 6, 25.5, 4, 6, 32.9),
    },
    'suburban, rural': {
        10: (1.79, 8.93, 19.52, 1.9, 10.7, 29.5),
        20: (1.14, 9.08, 18.17, 1.6, 10.0, 24.6),
        30: (1.14, 8.78, 18.42, 1.9, 11.2, 21.9),
        40: (0.92, 10.25, 18.28, 2.3, 11.6, 20.0),
        50: (1.42, 10.56, 18.63, 2.7, 11.8, 18.7),
        60: (1.56, 10.74, 17.68, 3.1, 10.8, 17.8),
        70: (0.85, 10.17, 16.50, 3.0, 10.8, 17.2),
        80: (0.72, 11.52, 16.30, 3.6, 10.8, 16.9),
        90: (0.72, 11.52, 16.30, 0.4, 10.8, 16.8),
    },
}

# Table 6.6.6.2.1-1: tropospheric attenuation with 99% probability at 20 GHz
# in Toulouse [dB], per reference elevation angle -- the baseline PL_s of
# system-level simulations above 6 GHz
T811_TROPOSPHERIC = (1.08, 0.48, 0.30, 0.22, 0.17, 0.13, 0.12, 0.12, 0.12)

# The model's convention for which platforms are spaceborne, i.e. above the
# ionosphere (the report says only "spaceborne BS above the ionosphere",
# section 6.8.2): a platform at least this high above the terminal [m]. An
# airborne platform flies at 8-50 km, a LEO satellite at 600-1500 km (table
# 4.5-1).
T811_SPACEBORNE_MIN_HEIGHT = 100e3


def _t811_table(ntn):
    return ('dense urban', 'urban', 'suburban, rural', 'suburban, rural')[int(ntn)]


def _t811_at(values, elev, interp):
    """Value of a table given at T811_REF_ANGLES for the elevation elev."""
    if interp:
        if elev <= 10:
            return values[0]
        if elev >= 90:
            return values[-1]
        i = int(math.floor((elev - 10) / 10))
        f = (elev - 10) / 10 - i
        return values[i] + f * (values[i + 1] - values[i])
    # "taken from the nearest reference elevation angle"; an angle halfway
    # between two takes the higher one
    nearest = 0
    for k, ref in enumerate(T811_REF_ANGLES):
        if abs(elev - ref) <= abs(elev - T811_REF_ANGLES[nearest]):
            nearest = k
    return values[nearest]


def _t811_geometry(d2D, dz, geo):
    """(elevation [deg], slant range [m]) of a platform dz above the terminal
    at horizontal playground distance d2D."""
    geo = int(geo)
    if geo == 1:
        return math.degrees(math.atan2(dz, d2D)), math.hypot(d2D, dz)
    if geo == 2:
        elev = min(90.0, max(0.0, math.degrees(math.atan2(dz, d2D))))
        return elev, t811_slant_range(elev, dz)
    # On the sphere: the terminal at (0, R), the platform at altitude dz above
    # the surface point at central angle d2D / R, both in the x-z plane. The
    # terminal's local vertical is +z, so the elevation is the angle of the
    # terminal-to-platform vector above the x axis, and the slant range its
    # length -- computed from the vector, not from eq. 6.6-3.
    R = T811_EARTH_RADIUS
    g = d2D / R
    vx = (R + dz) * math.sin(g)
    vz = (R + dz) * math.cos(g) - R
    return math.degrees(math.atan2(vz, vx)), math.hypot(vx, vz)


def t811_fspl(d, fc):
    # eq. 6.6-2: FSPL(d, fc) = 32.45 + 20 log10(fc) + 20 log10(d), d in m, fc in GHz
    return 32.45 + 20 * log10(fc) + 20 * log10(d)


def t811_slant_range(elev, h0):
    # eq. 6.6-3: d = sqrt(R_E^2 sin^2(alpha) + h0^2 + 2 h0 R_E) - R_E sin(alpha)
    R = T811_EARTH_RADIUS
    s = math.sin(math.radians(elev))
    return math.sqrt(R * R * s * s + h0 * h0 + 2 * h0 * R) - R * s


def t811_elevation(d2D, dz, geo):
    return _t811_geometry(d2D, dz, geo)[0]


def t811_slant(d2D, dz, geo):
    return _t811_geometry(d2D, dz, geo)[1]


def t811_auto_band(fc):
    # the model's convention for the band of tables 6.6.2-x: S below 6 GHz
    return 0.0 if fc < 6 else 1.0


def t811_p_los(elev, ntn, interp):
    percent = T811_LOS_PERCENT[_t811_table(ntn)]
    return _t811_at(tuple(p / 100 for p in percent), elev, interp)


def _t811_column(ntn, band, which):
    # which: 0 sigma_SF LOS, 1 sigma_SF NLOS, 2 CL NLOS
    rows = T811_SF_CL[_t811_table(ntn)]
    return tuple(rows[a][3 * int(band) + which] for a in T811_REF_ANGLES)


def t811_sigma(elev, ntn, band, los, interp):
    return _t811_at(_t811_column(ntn, band, 0 if los else 1), elev, interp)


def t811_cl(elev, ntn, band, los, interp):
    # "When the UE is in LOS condition, clutter loss is negligible and should
    # be set to 0 dB in the basic path loss model."
    if los:
        return 0.0
    return _t811_at(_t811_column(ntn, band, 2), elev, interp)


def t811_atmospheric(elev, Az):
    # eq. 6.6-8: PL_A(alpha, f) = A_zenith(f) / sin(alpha)
    return Az / math.sin(math.radians(elev))


def t811_scintillation(elev, fc, eq, interp, h0):
    # Section 6.6.6.1: ionospheric, only below 6 GHz, only within about +-20 deg
    # of the magnetic equator (PL_s = 0 elsewhere), and only on a link that
    # crosses the ionosphere, i.e. to a spaceborne platform. Eq. 6.6-13,
    # A_IS = P_fluc / sqrt(2), with step 2's scaling P_fluc = P_fluc(4 GHz)
    # (f/4)^-1.5 and the baseline P_fluc(4 GHz) = 1.1 dB: 2.2 dB at 2 GHz.
    if fc < 6:
        return 1.1 * (fc / 4) ** -1.5 / math.sqrt(2) if eq and h0 >= T811_SPACEBORNE_MIN_HEIGHT else 0.0
    # Section 6.6.6.2: tropospheric, only above 6 GHz; table 6.6.6.2.1-1
    if fc > 6:
        return _t811_at(T811_TROPOSPHERIC, elev, interp)
    return 0.0


def t811_pathloss(d2D, dz, fc, ntn, band, los, geo, interp, scint, eq, Az):
    # eq. 6.6-1 without the shadow fading and without PL_e (outdoor terminal):
    # FSPL + CL + PL_g + PL_s
    elev, d = _t811_geometry(d2D, dz, geo)
    pl = t811_fspl(d, fc) + t811_cl(elev, ntn, band, los, interp) + t811_atmospheric(elev, Az)
    if scint:
        pl += t811_scintillation(elev, fc, eq, interp, dz)
    return pl


def t811_sigma_link(d2D, dz, ntn, band, los, geo, interp):
    return t811_sigma(t811_elevation(d2D, dz, geo), ntn, band, los, interp)


def t811_p_los_link(d2D, dz, ntn, geo, interp):
    return t811_p_los(t811_elevation(d2D, dz, geo), ntn, interp)


# ============================================== Doppler speed of an NTN link
# Pradhan and Dawadi, "Evaluation of integrated framework for terrestrial-LEO
# 5G networks with new radio dual connectivity", Discover Networks 2:24 (2026),
# section 3.2.5: the Doppler speed of the Jakes fading of a satellite link is
# the radial relative speed of the satellite and the UE,
#
#   v_rad = |(v_sat - v_UE) . r_hat_{UE->sat}|                          (13)
#
# with r_hat the unit vector from the UE towards the satellite, used in the
# Jakes Doppler shift f_D = v_rad fc / c (14). The UE at (ux, uy, uz) with
# velocity (vux, vuy, vuz), the platform at (bx, by, bz) with (vbx, vby, vbz),
# all in m and m/s.
def ntn_radial_speed(ux, uy, uz, bx, by, bz, vux, vuy, vuz, vbx, vby, vbz):
    rx, ry, rz = bx - ux, by - uy, bz - uz
    r = math.sqrt(rx * rx + ry * ry + rz * rz)
    return abs((vbx - vux) * rx + (vby - vuy) * ry + (vbz - vuz) * rz) / r


def ntn_geometry_radial_speed(ux, uy, uz, bx, by, bz, vux, vuy, vuz, vbx, vby, vbz, geo):
    """The Doppler speed of the channel model for geometry option geo.

    geo 1 (flat) and geo 2 (flat elevation with the eq. 6.6-3 range, the
    geometry of Simu5G 1.3.0): eq. 13 on the playground vectors, as 1.3.0
    computed it. The eq. 6.6-3 range of geo 2 is not the distance between two
    moving points, so its rate of change is not a radial speed.

    geo 0 (spherical): eq. 13 on the points the playground positions map to on
    the sphere, i.e. the magnitude of the rate of change of the distance
    between them. Both endpoints are moved along their playground velocities
    and the distance is differentiated numerically; _t811_geometry obtains it
    from an Earth-centred vector, so no range-rate formula is shared with the
    model.
    """
    if (ux, uy, uz) == (bx, by, bz):
        return 0.0  # the model's convention for an undefined line of sight
    if int(geo) != 0:
        return ntn_radial_speed(ux, uy, uz, bx, by, bz, vux, vuy, vuz, vbx, vby, vbz)

    def distance_at(time):
        dx = (bx + vbx * time) - (ux + vux * time)
        dy = (by + vby * time) - (uy + vuy * time)
        dz = (bz + vbz * time) - (uz + vuz * time)
        return _t811_geometry(math.hypot(dx, dy), dz, geo)[1]

    dt = 0.01
    return abs((distance_at(-2 * dt) - 8 * distance_at(-dt)
                + 8 * distance_at(dt) - distance_at(2 * dt)) / (12 * dt))


# ================================================================= grading
FORMULAS = {name: fn for name, fn in sorted(globals().items())
            if inspect.isfunction(fn) and re.match(r"(t\d{3}|ntn)_", name)}


def parse(line):
    """Turn a #CASE line into a dict; values are floats except ref and scenario."""
    record = {}
    for field in line.split()[1:]:
        key, _, value = field.partition('=')
        record[key] = value if key in ('ref', 'scenario') else float(value)
    return record


def evaluate(record):
    """Evaluate the named formula at the parameters it declares.

    Returns (expected, "how it was called"), or (None, complaint).
    """
    fn = FORMULAS.get(record.get('ref'))
    if fn is None:
        return None, f"{record.get('ref')} is not a formula this script transcribes"
    names = inspect.signature(fn).parameters
    missing = [name for name in names if name not in record]
    if missing:
        return None, f"{record['ref']} needs {', '.join(missing)}, which the case does not report"
    args = {name: (bool(record[name]) if name == 'los' else record[name]) for name in names}
    call = f"{record['ref']}(" + ", ".join(f"{k}={v:g}" for k, v in args.items()) + ")"
    return fn(**args), call


def grade(filename):
    graded = 0
    failures = 0
    with open(filename) as f:
        for line in f:
            if not line.startswith('#CASE '):
                continue
            graded += 1
            record = parse(line)
            expected, call = evaluate(record)
            if expected is None:
                failures += 1
                print(f"FAILED: {call}")
                continue
            actual = record['actual']
            diff = abs(actual - expected)
            if not math.isfinite(actual) or not math.isfinite(expected) or diff > record['tol']:
                failures += 1
                print(f"FAILED: {call}: actual={actual:.9f} expected={expected:.9f} "
                      f"diff={diff:.9f} tol={record['tol']:g}")
            else:
                print(f"ok: {call} = {actual:.9f}")
    print(f"graded={graded} failures={failures}")


if __name__ == '__main__':
    if len(sys.argv) != 3 or sys.argv[1] != '--grade':
        sys.exit(f"usage: {sys.argv[0]} --grade <test output file>")
    grade(sys.argv[2])
