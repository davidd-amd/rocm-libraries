# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Emit a complete gfx1100 GEMM using the native register-budget policy."""

import argparse
import ctypes
from contextlib import chdir
from hashlib import sha256
import inspect
import json
from pathlib import Path
import re
import sys
from tempfile import TemporaryDirectory


TENSILE_PATH = Path('projects/hipblaslt/tensilelite')
HARNESS_PATH = Path('Tensile/Tests/unit/characterization/_codegen')
GFX1100_ISA = (11, 0, 0)
ARCH_CAPABILITIES = ('DeviceLDS', 'LdsGranularity', 'MaxWavesPerSimd')
REGISTER_CAPABILITIES = ('MaxVgpr', 'MaxSgpr', 'PhysicalMaxSgpr')
DEMAND_FIELDS = ('num_threads', 'lds_bytes', 'sgprs', 'vgprs', 'agprs', 'double_vgpr')
RESULT_FIELDS = ('raw_occupancy', 'max_vgprs', 'budget_occupancy', 'rounded_lds_bytes')


def digest(data):
    return sha256(data).hexdigest()


def unsigneds(values):
    if any(type(value) not in (int, bool) or not 0 <= value <= 0xffffffff for value in values):
        raise ValueError('the native register policy requires unsigned integer inputs')
    return (ctypes.c_uint * len(values))(*values)


class RegisterPolicy:
    def __init__(self, path):
        self.library = ctypes.CDLL(str(path))
        self.allocate = self.library.tensilelite_gemm_register_budget
        self.allocate.argtypes = [ctypes.POINTER(ctypes.c_uint)] * 3
        self.allocate.restype = ctypes.c_int

    def budget(self, states, demand):
        capabilities = tuple(states.archCaps[name] for name in ARCH_CAPABILITIES)
        capabilities += tuple(states.regCaps[name] for name in REGISTER_CAPABILITIES)
        result = (ctypes.c_uint * len(RESULT_FIELDS))()
        status = self.allocate(unsigneds(capabilities), unsigneds(demand), result)
        if status:
            raise ValueError(f'native register budgeting rejected gfx1100 inputs with status {status}')
        return dict(zip(ARCH_CAPABILITIES + REGISTER_CAPABILITIES, capabilities)), dict(zip(RESULT_FIELDS, result))


def native_writer_type(base, policy):
    class Gfx1100Writer(base):
        def __init__(self, assembler, debug):
            super().__init__(assembler, debug)
            self.budget_calls = []
            self.pool_limits = []

        def getOccupancy(self, numThreads, vgprs, sgprs, ldsSize, accvgprs=0, doubleVgpr=False):
            result = self.native_budget('getOccupancy', numThreads, ldsSize, sgprs, vgprs, accvgprs, bool(doubleVgpr))
            return result['raw_occupancy']

        def getMaxRegsForOccupancy(self, numThreads, vgprs, sgprs, ldsSize, accvgprs=0, doubleVgpr=False):
            result = self.native_budget('getMaxRegsForOccupancy', numThreads, ldsSize, sgprs, vgprs, accvgprs,
                                        bool(doubleVgpr))
            return result['max_vgprs'], result['budget_occupancy']

        def native_budget(self, operation, *demand):
            capabilities, result = policy.budget(self.states, demand)
            self.budget_calls.append({'operation': operation, 'capabilities': capabilities,
                                      'demand': dict(zip(DEMAND_FIELDS, demand)), 'result': result})
            return result

        def setOccupancy(self, kernel):
            index = len(self.budget_calls)
            max_vgprs, occupancy = super().setOccupancy(kernel)
            if len(self.budget_calls) != index + 1:
                raise ValueError('the gfx1100 store register pools did not consume one native budget')
            call = self.budget_calls[index]
            if (call['operation'], call['result']['max_vgprs'], call['result']['budget_occupancy']) != (
                    'getMaxRegsForOccupancy', max_vgprs, occupancy):
                raise ValueError('the gfx1100 store register pools received an unexpected budget')
            self.pool_limits.append({
                'budget_call': index, 'max_vgprs': max_vgprs, 'occupancy': occupancy,
                'vgpr_limit': self.states.regCaps['PhysicalMaxVgpr'] // occupancy,
                'sgpr_limit': self.states.regCaps['PhysicalMaxSgpr'] // occupancy,
                'vgpr_pool_size': self.vgprPool.size(), 'sgpr_pool_size': self.sgprPool.size(),
            })
            return max_vgprs, occupancy

    return Gfx1100Writer


def gfx1100_toolchain():
    from Tensile.Common.Capabilities import makeIsaInfoMap
    from Tensile.Toolchain.Assembly import makeAssemblyToolchain
    from Tensile.Toolchain.Validators import ToolchainDefaults, validateToolchain

    compiler = validateToolchain('amdclang++')
    bundler = validateToolchain(ToolchainDefaults.OFFLOAD_BUNDLER)
    assembler = makeAssemblyToolchain(compiler, bundler, 'default').assembler
    return assembler, makeIsaInfoMap([GFX1100_ISA], compiler)


def emit_gemm(source, logic, index, policy):
    tensile = source / TENSILE_PATH
    harness_path = tensile / HARNESS_PATH
    sys.path[:0] = [str(harness_path), str(tensile)]
    import codegen_harness as harness
    from config_harness import _emit_one
    from Tensile.Common.Types import DebugConfig
    from Tensile.KernelWriterAssembly import KernelWriterAssembly
    from Tensile.LibraryIO import parseLibraryLogicFile
    from Tensile.TensileCreateLibrary.Run import generateKernelObjectsFromSolutions

    writer_module = Path(inspect.getfile(KernelWriterAssembly)).resolve()
    if writer_module != tensile / 'Tensile/KernelWriterAssembly.py':
        raise ValueError('the imported Tensile writer is outside the requested source')
    if Path(harness.__file__).resolve() != harness_path / 'codegen_harness.py':
        raise ValueError('the imported codegen harness is outside the requested source')

    writer_type = native_writer_type(KernelWriterAssembly, policy)
    with harness._isolated_globals():
        assembler, arch_caps = gfx1100_toolchain()
        library = parseLibraryLogicFile(str(logic), assembler, False, False, False, arch_caps, False)
        solutions = library.solutions.values() if isinstance(library.solutions, dict) else library.solutions
        selected = [solution for solution in solutions if solution['SolutionIndex'] == index]
        if len(selected) != 1:
            raise ValueError(f'expected one library solution with SolutionIndex {index}')
        kernel, = generateKernelObjectsFromSolutions(selected)
        if not kernel['Valid'] or kernel['KernelLanguage'] != 'Assembly':
            raise ValueError('the selected solution must be a valid assembly kernel')
        if tuple(kernel['ISA']) != GFX1100_ISA:
            raise ValueError('the selected solution must target gfx1100')
        writer = writer_type(assembler, DebugConfig())
        name, source_text, error = _emit_one(writer, kernel, False, False)
        if error or not source_text:
            raise ValueError(f'gfx1100 GEMM generation failed for {name}: {error}')
        if not writer.pool_limits:
            raise ValueError('the selected GEMM did not exercise native store register allocation')
        final_pools = {'sgprs': writer.sgprPool.size(), 'vgprs': writer.vgprPool.size(), 'agprs': writer.agprPool.size()}

    source_text = source_text if isinstance(source_text, str) else source_text.decode('utf-8')
    if '.amdgcn_target "amdgcn-amd-amdhsa--gfx1100"' not in source_text:
        raise ValueError('writer did not emit a gfx1100 target directive')
    symbols = re.findall(r'^\s*\.amdhsa_kernel\s+(\S+)\s*$', source_text, re.MULTILINE)
    if len(symbols) != 1:
        raise ValueError('writer did not emit exactly one kernel descriptor')
    assembly = source_text.encode('utf-8')
    return assembly, {
        'target': 'gfx1100', 'solution_index': index, 'symbol': symbols[0],
        'assembly_bytes': len(assembly), 'assembly_sha256': digest(assembly),
        'final_pools': final_pools, 'budget_calls': writer.budget_calls, 'pool_limits': writer.pool_limits,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ('source', 'logic', 'register-policy', 'output'):
        parser.add_argument('--' + flag, type=Path, required=True)
    parser.add_argument('--solution-index', type=int, required=True)
    parser.add_argument('--receipt', type=Path)
    args = parser.parse_args()
    if args.solution_index < 0:
        parser.error('solution index must be nonnegative')
    output = args.output.resolve()
    receipt_path = args.receipt.resolve() if args.receipt else None
    if output == receipt_path or output.exists() or (receipt_path and receipt_path.exists()):
        parser.error('output and receipt must be fresh, separate files')
    library = args.register_policy.resolve()
    policy_hash = digest(library.read_bytes())
    source, logic = args.source.resolve(), args.logic.resolve()
    with TemporaryDirectory(prefix='tensilelite-gfx1100-') as scratch, chdir(scratch):
        assembly, receipt = emit_gemm(source, logic, args.solution_index, RegisterPolicy(library))
    if digest(library.read_bytes()) != policy_hash:
        raise ValueError('the native register policy changed during generation')
    receipt['register_policy_sha256'] = policy_hash

    with output.open('xb') as stream:
        stream.write(assembly)
    if receipt_path:
        with receipt_path.open('x', encoding='utf-8') as stream:
            stream.write(json.dumps(receipt, indent=2) + '\n')


if __name__ == '__main__':
    main()
