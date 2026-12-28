// VO-06. Input units are cycles per operation. Output has no unit.
record Cycles {
  syscall_getticks: f64, vdso_clock_gettime: f64, syscall_gettid: f64,
  ipc_posix_getuid: f64, ipc_vfs_stat: f64, calib_alu_loop: f64,
  ipc_parallel_4proc_getuid: f64, ipc_parallel_4proc_vfs_stat: f64
}
record Ratios {
  vdso_vs_syscall_x: Option<f64>, ipc_posix_per_syscall: Option<f64>,
  ipc_vfs_per_syscall: Option<f64>, ipc_posix_per_alu: Option<f64>,
  ipc_vfs_per_alu: Option<f64>, parallel_4proc_getuid_ratio: Option<f64>,
  parallel_4proc_vfs_stat_ratio: Option<f64>
}
fn ratio(n: f64, d: f64) -> Option<f64> {
  if n > 0.0 && d > 0.0 { return Option<f64>::Some(n / d); }
  return Option<f64>::None;
}
fn compare(c: Cycles) -> Ratios {
  return Ratios {
    vdso_vs_syscall_x: ratio(c.syscall_getticks, c.vdso_clock_gettime),
    ipc_posix_per_syscall: ratio(c.ipc_posix_getuid, c.syscall_gettid),
    ipc_vfs_per_syscall: ratio(c.ipc_vfs_stat, c.syscall_gettid),
    ipc_posix_per_alu: ratio(c.ipc_posix_getuid, c.calib_alu_loop),
    ipc_vfs_per_alu: ratio(c.ipc_vfs_stat, c.calib_alu_loop),
    parallel_4proc_getuid_ratio: ratio(c.ipc_posix_getuid, c.ipc_parallel_4proc_getuid),
    parallel_4proc_vfs_stat_ratio: ratio(c.ipc_vfs_stat, c.ipc_parallel_4proc_vfs_stat)
  };
}
