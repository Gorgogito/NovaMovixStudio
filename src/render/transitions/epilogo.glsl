
void main()
{
    progress = ubuf.info.x;
    ratio = ubuf.info.y;
    movixColor = transition(vec2(vTexcoord.x, 1.0 - vTexcoord.y));
}
