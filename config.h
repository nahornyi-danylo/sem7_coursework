
#define syscall_read_time_before_cache 150
#define syscall_read_time_before_driver 150
#define syscall_write_time_before_cache 150
#define syscall_write_time_before_driver 150
#define disk_intr_time 50
#define quantum_time 6500
#define before_writing_time 7000
#define after_reading_time 7000

#define buffers_num 5
#define lfu_left_limit 2
#define lfu_middle_limit 1

#if (lfu_middle_limit + lfu_left_limit >= buffers_num)
#error Invalid cache buffer configuration
#endif

#define tracks_num 10
#define sectors_per_track 500
#define track_seek_time 500
#define rewind_seek_time 10

#define rpm 7500
#define rotation_delay_time (((60 * 1000 * 1000)/rpm)/2)
#define sector_access_time ((rotation_delay_time * 2)/sectors_per_track)

#define IO_FIFO 0
#define IO_LOOK 1
#define IO_NLOOK 2
#define IO_STRATEGY IO_FIFO

#if (IO_STRATEGY != IO_FIFO && IO_STRATEGY != IO_LOOK && IO_STRATEGY != IO_NLOOK)
#error IO strategy should be known
#endif

#define look_max_consecutive_per_track 1
#define nlook_max_queue_size 2
