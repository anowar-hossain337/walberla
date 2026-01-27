# This file is part of waLBerla. waLBerla is free software: you can
# redistribute it and/or modify it under the terms of the GNU General Public
# License as published by the Free Software Foundation, either version 3 of
# the License, or (at your option) any later version.
#
# waLBerla is distributed in the hope that it will be useful, but WITHOUT
# ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
# FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
# more details.
#
# You should have received a copy of the GNU General Public License along
# with waLBerla (see COPYING.txt). If not, see <http://www.gnu.org/licenses/>.

from argparse import ArgumentParser

import sympy as sp
import pystencils as ps
from lbmpy import LBStencil, LBMConfig, Method, Stencil
from lbmpy.boundaries import NoSlip, SimpleExtrapolationOutflow, UBB
from pystencilssfg import SourceFileGenerator
from sweepgen import Sweep, get_build_config
from sweepgen.boundaries import GenericHBB
from sweepgen.prefabs import LbmBulk


# Code generation for D2Q9 boundaries (inflow/outflow/no-slip walls)
# Namespace: LBComplexBC::gen
# Generated header will provide factories compatible with blockforest link selection.
with SourceFileGenerator(keep_unknown_argv=True) as sfg:
    sfg.namespace("LBComplexBC::gen")

    parser = ArgumentParser()
    parser.add_argument("-t", "--target", choices=["cpu", "gpu"], default="cpu")
    args = parser.parse_args(sfg.context.argv)

    build_cfg = get_build_config(sfg)
    build_cfg.target = ps.Target[args.target.upper()]

    stencil = LBStencil(Stencil.D3Q19)
    omega = sp.symbols("omega")
    inflow_vel = sp.symbols("inflow_vel")

    lbm_cfg = LBMConfig(
        stencil=stencil,
        method=Method.SRT,
        relaxation_rate=omega,
        compressible=True,
    )

    lbm_bulk = LbmBulk(sfg, "LBM", lbm_cfg)
    sfg.generate(lbm_bulk)

    rho, u = lbm_bulk.rho, lbm_bulk.u

    initial_state_assignments = [
        ps.Assignment(rho(), 1),
        ps.Assignment(u(0), inflow_vel)
    ]

    init_fields = Sweep("IntializeMacroFields", initial_state_assignments)
    sfg.generate(init_fields)

    # Wall: no-slip bounce-back
    no_slip = GenericHBB(NoSlip(name="NoSlip"), lbm_bulk.lb_method, lbm_bulk.pdfs)
    sfg.generate(no_slip)

    # Inflow: UBB with prescribed x-velocity
    ubb = GenericHBB(UBB((inflow_vel, 0, 0), name="UBB"), lbm_bulk.lb_method, lbm_bulk.pdfs)
    sfg.generate(ubb)

    # Outflow: simple extrapolation
    outflow = GenericHBB(
        SimpleExtrapolationOutflow((1, 0, 0), stencil, name="Outflow"),
        lbm_bulk.lb_method,
        lbm_bulk.pdfs,
    )
    sfg.generate(outflow)
