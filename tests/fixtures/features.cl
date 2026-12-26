kernel void count(volatile global atomic_int *counter)
{
    atomic_fetch_add(counter, 1);
    get_global_id(0);
}
