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
from lbmpy import relaxation_rate_from_lattice_viscosity
from pystencilssfg import SourceFileGenerator
from sweepgen import Sweep, get_build_config
from sweepgen.boundaries import GenericHBB
from sweepgen.boundaries.linkwise import NoSlip as LinkwiseNoSlip
from sweepgen.prefabs import LbmBulk



# Code generation for hybrid boundary handling
# Namespace: LBComplexHybrid::gen
# Generated boundaries only for domain inflow/outflow/walls
# Mesh obstacles handled by traditional boundary handling
with SourceFileGenerator(keep_unknown_argv=True) as sfg:
    sfg.namespace("LBComplexHybrid::gen")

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
        compressible=False,
    )

    # Note: For hybrid approach, we generate boundaries that work with PdfField
    # rather than GenPdfField to maintain compatibility with traditional boundaries
    lbm_bulk = LbmBulk(sfg, "LBM", lbm_cfg)
    sfg.generate(lbm_bulk)

    # rho, u = lbm_bulk.rho, lbm_bulk.u

    # Domain wall: no-slip (for domain boundaries only, not mesh)
    # Note: GenericHBB only supports simple boundaries without additional data
    # FreeSlip requires additional data, so we use NoSlip here
    no_slip = GenericHBB(LinkwiseNoSlip(name="NoSlip"), lbm_bulk.lb_method, lbm_bulk.pdfs)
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
